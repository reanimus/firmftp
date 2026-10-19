/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ftp.h"
#include "ftp_memory.h"
#include "net_ip.h"
#include "lwip/tcp.h"
#include "lwip/priv/tcp_priv.h"
#include "lwip/sys.h"
#include <string.h>
_Static_assert(TCP_WND<=UINT16_MAX&&TCP_WND>=FTP_CHUNK,"Bounded FTP receive ring");
typedef struct {
 FtpSession ftp;struct tcp_pcb *control,*data,*passive;
 struct pbuf *input;uint16_t offset,port,upload_head,upload_count;bool upload_fin;
 uint8_t upload_buffer[TCP_WND];
} Client;
static FTP_WORK Client clients[FTP_MAX_SESSIONS];
static struct tcp_pcb *listener;
static const FtpConfig *config;
static FtpResult total;
static unsigned turn;
static bool active,stopping;
static void detach(struct tcp_pcb *p)
{tcp_arg(p,NULL);tcp_recv(p,NULL);tcp_sent(p,NULL);tcp_err(p,NULL);tcp_poll(p,NULL,0);}
static void unlisten(void *ctx)
{Client *c=ctx;if(c->passive) {tcp_close(c->passive);c->passive=NULL;}}
static void data_error(void *,err_t);
static err_t data_sent(void *,struct tcp_pcb *,u16_t);
static err_t data_rx(void *,struct tcp_pcb *,struct pbuf *,err_t);
static bool close_data(void *ctx,bool abort)
{
 Client *c=ctx;
 c->upload_head=c->upload_count=0;c->upload_fin=false;
 if(!c->data) return true;
 if(abort) {ftp_event_socket(&c->ftp,FTP_SOCKET_ABORT,0,c->data->local_port);detach(c->data);tcp_abort(c->data);c->data=NULL;return true;}
 /* Leave callbacks attached if close needs retry. */
 struct tcp_pcb *p=c->data;
 detach(p);err_t e=tcp_close(p);if(e!=ERR_OK) {tcp_arg(p,c);tcp_recv(p,data_rx);tcp_sent(p,data_sent);tcp_err(p,data_error);return false;}
 /* tcp_close may free a PCB (e.g. CLOSE_WAIT); never dereference p now. */
 c->data=NULL;return true;
}
static bool write_tcp(struct tcp_pcb *p,const void *data,size_t n)
{
 if(!p||n>tcp_sndbuf(p)) return false;
 err_t e=tcp_write(p,data,(u16_t)n,TCP_WRITE_FLAG_COPY);
 if(e!=ERR_OK) return false;
 tcp_output(p);return true;
}
static bool control_out(void *ctx,const void *p,size_t n) {return write_tcp(((Client *)ctx)->control,p,n);}
static bool data_out(void *ctx,const void *p,size_t n) {return write_tcp(((Client *)ctx)->data,p,n);}
static void data_error(void *ctx,err_t err)
{Client *c=ctx;ftp_event_socket(&c->ftp,FTP_SOCKET_DATA_ERROR,err,c->port);c->data=NULL;ftp_data_lost(&c->ftp);}
static err_t data_sent(void *ctx,struct tcp_pcb *p,u16_t n)
{(void)p;Client *c=ctx;ftp_acked(&c->ftp,n);return c->data==p?ERR_OK:ERR_ABRT;}
static err_t data_rx(void *ctx,struct tcp_pcb *p,struct pbuf *b,err_t err)
{
 Client *c=ctx;(void)p;
 if(err) {ftp_event_socket(&c->ftp,FTP_SOCKET_DATA_ERROR,err,c->port);if(b) pbuf_free(b);ftp_data_lost(&c->ftp);return ERR_ABRT;}
 if(b) {
  /* Fixed capacity equals the advertised receive window. Credit is returned
   * only after storage completes, so ordinary bursts fit without refusing a
   * pbuf (and waiting for lwIP's retry timer). No allocation in this callback. */
  if(b->tot_len>sizeof(c->upload_buffer)-c->upload_count) {++c->ftp.result.rx_refused;return ERR_MEM;}
  size_t tail=(c->upload_head+c->upload_count)%sizeof(c->upload_buffer);
  size_t first=sizeof(c->upload_buffer)-tail;if(first>b->tot_len) first=b->tot_len;
  pbuf_copy_partial(b,c->upload_buffer+tail,(u16_t)first,0);
  pbuf_copy_partial(b,c->upload_buffer,(u16_t)(b->tot_len-first),(u16_t)first);
  c->upload_count+=b->tot_len;
  if(c->upload_count>c->ftp.result.rx_buffer_high) c->ftp.result.rx_buffer_high=c->upload_count;
  pbuf_free(b);return ERR_OK;
 }
 c->upload_fin=true;
 /* A receiver may half-close its unused write direction. Remaining download
  * still requires ACKs. RST/error or progress deadline detects abandonment. */
 return ERR_OK;
}
static err_t data_accept(void *ctx,struct tcp_pcb *p,err_t err)
{
 Client *c=ctx;
 if(err||!c->control||c->data||!c->ftp.passive_port||!ip_addr_cmp(&p->remote_ip,&c->control->remote_ip)) {ftp_event_socket(&c->ftp,FTP_SOCKET_REJECT,err?err:!c->control?1:c->data?2:!c->ftp.passive_port?3:4,p->local_port);tcp_abort(p);return ERR_ABRT;}
 ftp_event_socket(&c->ftp,FTP_SOCKET_ACCEPT,0,p->local_port);
 c->upload_fin=false;c->data=p;tcp_arg(p,c);tcp_recv(p,data_rx);tcp_err(p,data_error);tcp_sent(p,data_sent);tcp_nagle_disable(p);
 unlisten(c);ftp_connected(&c->ftp);return ERR_OK;
}
static bool port_used(uint16_t port)
{
 /* Include closing/TIME_WAIT connections, not only live listener pointers. */
 for(unsigned i=0;i<config->sessions;++i) if(clients[i].passive&&clients[i].port==port) return true;
 struct tcp_pcb *const lists[]={tcp_active_pcbs,tcp_tw_pcbs,tcp_bound_pcbs};
 for(unsigned i=0;i<3;++i) for(const struct tcp_pcb *p=lists[i];p;p=p->next) if(p->local_port==port) return true;
 return false;
}
static uint16_t passive(void *ctx,uint16_t first,uint16_t last)
{
 Client *c=ctx;
 for(uint32_t port=first;port<=last;++port) {
  if(port_used((uint16_t)port)) continue;
  struct tcp_pcb *p=tcp_new_ip_type(IPADDR_TYPE_V4);if(!p) return 0;
  if(tcp_bind(p,IP_ANY_TYPE,(u16_t)port)!=ERR_OK) {tcp_abort(p);continue;}
  struct tcp_pcb *l=tcp_listen(p);if(!l) {tcp_abort(p);return 0;}
  c->passive=l;c->port=(uint16_t)port;tcp_arg(l,c);tcp_accept(l,data_accept);ftp_event_socket(&c->ftp,FTP_SOCKET_LISTEN,0,(uint16_t)port);return (uint16_t)port;
 }
 return 0;
}
static void discard(Client *c)
{if(c->input) pbuf_free(c->input);c->input=NULL;c->offset=0;}
static void control_error(void *ctx,err_t err)
{Client *c=ctx;ftp_event_socket(&c->ftp,FTP_SOCKET_CONTROL_ERROR,err,config->port);c->control=NULL;discard(c);ftp_control_lost(&c->ftp);}
static err_t control_rx(void *ctx,struct tcp_pcb *p,struct pbuf *b,err_t err)
{
 Client *c=ctx;(void)p;
 if(err) {ftp_event_socket(&c->ftp,FTP_SOCKET_CONTROL_ERROR,err,config->port);if(b) pbuf_free(b);ftp_control_lost(&c->ftp);return ERR_OK;}
 if(!b) {ftp_event_socket(&c->ftp,FTP_SOCKET_CONTROL_FIN,0,config->port);ftp_control_lost(&c->ftp);return ERR_OK;}
 if(c->input) return ERR_MEM;
 c->input=b;c->offset=0;return ERR_OK;
}
static err_t control_accept(void *ctx,struct tcp_pcb *p,err_t err)
{
 (void)ctx;
 if(!err&&active&&!stopping) for(unsigned i=0;i<config->sessions;++i) {
  Client *c=&clients[i];if(c->control||c->ftp.result.session||c->ftp.fs_pending) continue;
  uint8_t peer[4];memcpy(peer,&ip_2_ip4(&p->remote_ip)->addr,4);
  if(!ftp_accept_from(&c->ftp,sys_now(),peer)) continue;
  c->control=p;tcp_arg(p,c);tcp_recv(p,control_rx);tcp_err(p,control_error);tcp_nagle_disable(p);return ERR_OK;
 }
 ftp_event_busy();
 static const char busy[]="421 Session limit reached\r\n";
 if(err||tcp_write(p,busy,sizeof(busy)-1,TCP_WRITE_FLAG_COPY)!=ERR_OK||tcp_close(p)!=ERR_OK) {tcp_abort(p);return ERR_ABRT;}
 return ERR_OK;
}
bool ftp_server_start(uint32_t now,const FtpConfig *c,const FtpIo *storage)
{
 (void)now;if(active||!c||!storage||!c->sessions||c->sessions>FTP_MAX_SESSIONS||!net_ip_result()->ready) return false;
 config=c;memset(clients,0,sizeof(clients));memset(&total,0,sizeof(total));turn=0;stopping=false;
 for(unsigned i=0;i<c->sessions;++i) {
  FtpIo io=storage[i];io.ctx=&clients[i];io.control=control_out;io.data=data_out;io.listen=passive;io.unlisten=unlisten;io.close_data=close_data;
  ftp_init(&clients[i].ftp,c,&io);memcpy(clients[i].ftp.address,net_ip_result()->lease,4);
 }
 struct tcp_pcb *p=tcp_new_ip_type(IPADDR_TYPE_V4);if(!p) return false;
 if(tcp_bind(p,IP_ANY_TYPE,c->port)) {tcp_abort(p);return false;}
 listener=tcp_listen(p);if(!listener) {tcp_abort(p);return false;}
 tcp_accept(listener,control_accept);active=true;total.running=true;return true;
}
void ftp_server_tick(uint32_t now)
{
 if(!active) return;
 /* Rotate first session for fair acquisition of the single SD request slot. */
 for(unsigned n=0;n<config->sessions;++n) {
  Client *c=&clients[(turn+n)%config->sessions];ftp_tick(&c->ftp,now);
  if(c->control&&c->input&&!c->ftp.dead&&!c->ftp.closing) {
   uint8_t bytes[256];u16_t len=c->input->tot_len-c->offset;if(len>sizeof(bytes)) len=sizeof(bytes);
   pbuf_copy_partial(c->input,bytes,len,c->offset);size_t used=ftp_feed(&c->ftp,bytes,len);
   /* PASS fragments and packet buffers are not retained beyond consumption. */
   volatile uint8_t *wipe=bytes;for(unsigned k=0;k<sizeof(bytes);++k) wipe[k]=0;
   if(used) {c->offset+=(u16_t)used;tcp_recved(c->control,(u16_t)used);}
   if(c->offset==c->input->tot_len) discard(c);
  }
  if(c->data&&c->upload_count) {
   if(c->ftp.result.transferring&&!c->ftp.uploading) ftp_data_lost(&c->ftp);
   else {
    size_t len=sizeof(c->upload_buffer)-c->upload_head;
    if(len>c->upload_count) len=c->upload_count;
    size_t used=ftp_upload_receive(&c->ftp,c->upload_buffer+c->upload_head,len);
    /* receive may abort/clear the socket on an oversized upload. */
    if(c->data) {
     c->upload_head=(uint16_t)((c->upload_head+used)%sizeof(c->upload_buffer));
     c->upload_count-=(uint16_t)used;
    }
   }
  }
  if(c->data) {
   size_t credit=ftp_upload_credit(&c->ftp);if(credit) tcp_recved(c->data,(u16_t)credit);
   /* Defensive fallback for refused input: retry in application context as
    * soon as room exists, without requiring another packet or timer wakeup. */
   if(c->data->refused_data&&c->upload_count<sizeof(c->upload_buffer)) {
    ++c->ftp.result.rx_retries;
    (void)tcp_process_refused_data(c->data);
   }
   if(c->data&&c->upload_fin&&!c->upload_count) ftp_upload_eof(&c->ftp);
  }
  if(c->control&&ftp_session_done(&c->ftp)) {
   struct tcp_pcb *p=c->control;
   if(c->ftp.dead) {detach(p);tcp_abort(p);c->control=NULL;discard(c);}
   else {
    /* Callbacks must not retain this reusable slot after graceful close. */
    detach(p);if(tcp_close(p)!=ERR_OK) tcp_abort(p);c->control=NULL;discard(c);
   }
  }
  if(c->control) tcp_output(c->control);
  if(c->data) tcp_output(c->data);
 }
 turn=(turn+1)%config->sessions;
}
static void purge(void)
{
 struct tcp_pcb **lists[]={&tcp_active_pcbs,&tcp_tw_pcbs,&tcp_bound_pcbs};
 for(unsigned i=0;i<3;++i) {
  struct tcp_pcb *p=*lists[i];while(p) {struct tcp_pcb *next=p->next;
   if(p->local_port==config->port||(p->local_port>=config->first&&p->local_port<=config->last)) {detach(p);tcp_abort(p);}p=next;
  }
 }
}
void ftp_server_stop(void)
{
 if(!active||stopping) return;
 stopping=true;
 if(listener) {tcp_close(listener);listener=NULL;}
 for(unsigned i=0;i<config->sessions;++i) {
  Client *c=&clients[i];ftp_stop(&c->ftp);
  if(c->control) {detach(c->control);tcp_abort(c->control);c->control=NULL;}discard(c);
 }
 purge();
}
bool ftp_server_drained(void)
{
 if(!active) return true;
 if(!stopping) return false;
 for(unsigned i=0;i<config->sessions;++i) if(!clients[i].ftp.result.stopped) return false;
 active=false;total.stopped=true;return true;
}
const FtpResult *ftp_server_result(void)
{
 FtpResult r={0};r.running=active&&!stopping;r.stopped=total.stopped;
 if(config) for(unsigned i=0;i<config->sessions;++i) {
  const FtpResult *s=&clients[i].ftp.result;
#define SUM(k) r.k+=s->k
  SUM(sessions);SUM(logins);SUM(login_failures);SUM(commands);SUM(malformed);SUM(transfers);SUM(aborts);SUM(fs_errors);SUM(io_errors);SUM(file_read);SUM(queued);SUM(acked);SUM(skipped_entries);SUM(received);SUM(written);SUM(prefix_copied);SUM(synced);SUM(uploads);SUM(retained_temps);SUM(rx_refused);SUM(rx_retries);SUM(write_jobs);SUM(write_ms);
#undef SUM
  if(s->rx_buffer_high>r.rx_buffer_high) r.rx_buffer_high=s->rx_buffer_high;
  if(s->max_fs_ms>r.max_fs_ms) r.max_fs_ms=s->max_fs_ms;
  r.session|=s->session;r.authenticated|=s->authenticated;r.transferring|=s->transferring;
 }
 total=r;return &total;
}
