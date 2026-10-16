/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ftp.h"
#include "ftp_time.h"
#include <strings.h>
#include "ftp_memory.h"
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
static FTP_WORK FtpEvent events[FTP_EVENT_CAPACITY];
/* Serialized event-loop polling, never recursively entered. Keep the enlarged
 * directory/result scratch off the 8 KiB ARM11 application stack. */
static FTP_WORK FtpFsResult poll_result;
static unsigned event_head,event_count;
static uint64_t event_sequence,event_dropped;
static FtpEvent *event(FtpSession *f,FtpEventType type,int code)
{
 if(event_count==FTP_EVENT_CAPACITY){++event_dropped;return NULL;}
 FtpEvent *e=&events[(event_head+event_count++)%FTP_EVENT_CAPACITY];
 memset(e,0,sizeof(*e));e->type=type;e->code=code;
 if(!f)return e;
 e->session=f->event_session;memcpy(e->peer,f->peer,4);e->state=f->state;
 if(type==FTP_EVENT_UPLOAD_START||type==FTP_EVENT_DOWNLOAD_START||
    type==FTP_EVENT_TRANSFER_DONE||type==FTP_EVENT_TRANSFER_FAILED||type==FTP_EVENT_STORAGE_ERROR||type==FTP_EVENT_MANAGED) {
  e->transfer=f->transfer_kind;
  e->bytes=f->transfer_kind==FTP_TRANSFER_UPLOAD?f->upload_written:f->transfer_acked;
  memcpy(e->path,f->path,sizeof(e->path));e->path[sizeof(e->path)-1]=0;
 }
 return e;
}
void ftp_event_socket(FtpSession *f,FtpSocketEvent kind,int code,uint16_t port)
{FtpEvent *e=event(f,FTP_EVENT_SOCKET,code);if(e){e->socket=kind;e->port=port;}}
bool ftp_event_pop(FtpEvent *e)
{if(!e||!event_count)return false;*e=events[event_head];memset(&events[event_head],0,sizeof(*e));event_head=(event_head+1)%FTP_EVENT_CAPACITY;--event_count;return true;}
uint64_t ftp_event_dropped(void) {return event_dropped;}
void ftp_event_busy(void) {event(NULL,FTP_EVENT_BUSY,421);}
static uint32_t temp_sequence; /* Shared by all sessions; bounded, never wraps. */
static void erase(void *p,size_t n) { volatile unsigned char *b=p;while(n--) *b++=0; }
static void reply(FtpSession *f,const char *fmt,...)
{
 if(f->dead) return;
 va_list ap;va_start(ap,fmt);int n=vsnprintf(f->reply+f->reply_n,sizeof(f->reply)-f->reply_n,fmt,ap);va_end(ap);
 if(n<0||(size_t)n>=sizeof(f->reply)-f->reply_n) {f->dead=true;f->reply_n=0;return;}
 f->reply_n+=(size_t)n;
}
static void sockets(FtpSession *f)
{
 f->io.unlisten(f->io.ctx);f->io.close_data(f->io.ctx,true);
 f->passive_port=0;f->connected=false;
}
static void cleanup(FtpSession *f,int code)
{
 sockets(f);f->rename_ready=f->rename_pending=false;f->chunk_n=0;f->completion=code;f->state=FTP_CLEANUP;
}
static bool job(FtpSession *f,FtpOp op)
{
 if(f->fs_pending) return false;
 if(op==FTP_UPLOAD_CREATE||op==FTP_UPLOAD_WRITE||op==FTP_UPLOAD_PUBLISH||op==FTP_UPLOAD_DROP) {
  if(!f->io.upload||!f->io.upload(f->io.fs_ctx,op,f->path,f->temporary,f->chunk,op==FTP_UPLOAD_WRITE?f->chunk_n:0)) return false;
  if(op==FTP_UPLOAD_WRITE){f->write_n=f->chunk_n;f->prefix_write=f->state==FTP_PREFIX_WRITE;}
 } else if(op==FTP_MKDIR||op==FTP_DELETE||op==FTP_RMDIR||op==FTP_RENAME) {
  if(!f->io.manage||!f->io.manage(f->io.fs_ctx,op,op==FTP_RENAME?f->rename_from:f->path,f->path)) return false;
 } else if(op==FTP_DIRECT_OPEN){
  if(!f->io.open_upload||!f->io.open_upload(f->io.fs_ctx,f->path,f->offset))return false;
 } else if(op==FTP_SET_TIME){
  if(!f->io.set_time||!f->io.set_time(f->io.fs_ctx,f->path,f->fat_time))return false;
 } else if(op==FTP_SEEK) {
  if(!f->io.seek||!f->io.seek(f->io.fs_ctx,f->offset))return false;
 } else if(!f->io.begin(f->io.fs_ctx,op,f->path)) return false; /* Shared owner busy; retry next tick. */
 f->job=op;f->fs_pending=true;f->job_at=f->now;return true;
}
void ftp_init(FtpSession *f,const FtpConfig *c,const FtpIo *io)
{memset(f,0,sizeof(*f));f->config=c;f->io=*io;strcpy(f->cwd,"/");f->result.running=true;f->facts=7;}
bool ftp_accept(FtpSession *f,uint32_t now) {return ftp_accept_from(f,now,NULL);}
bool ftp_accept_from(FtpSession *f,uint32_t now,const uint8_t peer[4])
{
 if(!f->result.running||f->result.session||f->fs_pending||f->file||f->dir) return false;
 FtpResult r=f->result;const FtpConfig *c=f->config;FtpIo io=f->io;uint8_t ip[4];memcpy(ip,f->address,4);
 ftp_init(f,c,&io);f->result=r;memcpy(f->address,ip,4);
 f->result.session=true;f->result.authenticated=false;f->result.transferring=false;
 if(peer)memcpy(f->peer,peer,4);
 f->event_session=++event_sequence;event(f,FTP_EVENT_CONNECTED,0);
 f->now=f->last=now;++f->result.sessions;reply(f,"220 firmftp; trusted LAN only\r\n");return true;
}
static bool secret_equal(const char *a,const char *b)
{
 size_t an=strlen(a),bn=strlen(b);unsigned diff=(unsigned)(an^bn);
 for(size_t i=0;i<64;++i) diff|=(i<an?(unsigned char)a[i]:0)^(i<bn?(unsigned char)b[i]:0);
 return diff==0;
}
static void command(FtpSession *f)
{
 uint64_t restart=f->restart;f->restart=0;
 bool rename_ready=f->rename_ready;f->rename_ready=f->rename_pending=false;
 char *arg=strchr(f->line,' ');if(arg) *arg++=0;else arg=f->line+strlen(f->line);
 for(char *p=f->line;*p;++p) {if(*p>='a'&&*p<='z') *p=(char)(*p-'a'+'A');if(*p<'A'||*p>'Z') {reply(f,"500 Invalid command\r\n");return;}}
 const char *cmd=f->line;++f->result.commands;
 /* RNTO must immediately follow a successful RNFR. Any intervening command,
  * including re-login, NOOP and malformed sequence, consumes the token. */
 /* QUIT is orderly, unlike ABOR/control loss. Finish the outstanding operation
  * and its terminal reply before 221; existing progress deadlines still apply. */
 if(!strcmp(cmd,"QUIT")) {f->quit_pending=true;return;}
 if(!strcmp(cmd,"NOOP")) {reply(f,"200 OK\r\n");return;}
 if(!strcmp(cmd,"ABOR")) {
  if((f->state==FTP_UPLOAD_PUBLISHING||f->state==FTP_MANAGE||f->state==FTP_MFMT)&&f->fs_pending) {reply(f,"225 Commit already in progress\r\n");return;}
  if(f->state!=FTP_IDLE) {++f->result.aborts;cleanup(f,226);}
  else {sockets(f);reply(f,"225 No transfer\r\n");} return;
 }
 if(f->state!=FTP_IDLE) {reply(f,"450 Operation in progress\r\n");return;}
 if(!strcmp(cmd,"USER")) {
  sockets(f);f->result.authenticated=false;f->user_ok=secret_equal(arg,f->config->user);
  strcpy(f->cwd,"/");reply(f,"331 Password required\r\n");return;
 }
 if(!strcmp(cmd,"PASS")) {
  bool good=secret_equal(arg,f->config->password)&&f->user_ok;f->user_ok=false;
  if(good) {f->result.authenticated=true;++f->result.logins;event(f,FTP_EVENT_LOGIN,230);reply(f,"230 Logged in\r\n");}
  else {f->result.authenticated=false;++f->result.login_failures;++f->attempts;event(f,FTP_EVENT_LOGIN_FAILED,530);reply(f,"530 Login failed\r\n");if(f->attempts>=3) f->closing=true;}
  return;
 }
 if(!strcmp(cmd,"SYST")) {reply(f,"215 UNIX Type: L8\r\n");return;}
 if(!strcmp(cmd,"FEAT")) {reply(f,"211-Features\r\n EPSV\r\n PASV\r\n SIZE\r\n REST STREAM\r\n MDTM\r\n MFMT\r\n UTF8\r\n MLST Type%s;Size%s;Modify%s;\r\n211 End\r\n",f->facts&1?"*":"",f->facts&2?"*":"",f->facts&4?"*":"");return;}
 if(!strcmp(cmd,"AUTH")||!strcmp(cmd,"PBSZ")||!strcmp(cmd,"PROT")||!strcmp(cmd,"PORT")||!strcmp(cmd,"EPRT")) {reply(f,"502 Unsupported\r\n");return;}
 if(!f->result.authenticated) {reply(f,"530 Login required\r\n");return;}
 if(!strcmp(cmd,"ALLO")) {reply(f,"202 Preallocation unnecessary\r\n");return;}
 if(!strcmp(cmd,"MFMT")) {
  if(!f->config->writes||!f->config->unlocked||!f->io.set_time){reply(f,"550 Writes disabled or locally locked\r\n");return;}
  char *path=strchr(arg,' ');int64_t utc;
  if(!path){reply(f,"501 Timestamp and path required\r\n");return;}
  *path++=0;
  if(!ftp_time_parse(arg,&utc)){reply(f,"501 Invalid timestamp\r\n");return;}
  f->fat_time=ftp_utc_fat(utc,f->config->timezone_offset_minutes);
  if(!f->fat_time){reply(f,"550 Timestamp outside FAT range\r\n");return;}
  if(!*path||!ftp_path(f->cwd,path,f->path)||!strcmp(f->path,"/")){reply(f,"550 Invalid path or root\r\n");return;}
  sockets(f);f->state=FTP_MFMT;return;
 }
 if(!strcmp(cmd,"OPTS")) {
  if(!strcasecmp(arg,"UTF8 ON")){reply(f,"200 UTF8 enabled\r\n");return;}
  if(!strncasecmp(arg,"MLST",4)&&(!arg[4]||arg[4]==' ')) {
   unsigned facts=0;char *p=arg+4;if(*p)++p;
   while(*p){char *end=strchr(p,';');if(!end||end==p){reply(f,"501 Invalid MLST fact list\r\n");return;}
    *end=0;if(!strcasecmp(p,"Type"))facts|=1;else if(!strcasecmp(p,"Size"))facts|=2;else if(!strcasecmp(p,"Modify"))facts|=4;
    for(char *q=p;*q;++q)if(!((*q>='A'&&*q<='Z')||(*q>='a'&&*q<='z')||(*q>='0'&&*q<='9')||*q=='.'||*q=='-')){reply(f,"501 Invalid fact\r\n");return;}
    p=end+1;
   }
   f->facts=facts;reply(f,"200 MLST OPTS %s%s%s\r\n",facts&1?"Type;":"",facts&2?"Size;":"",facts&4?"Modify;":"");return;
  }
  reply(f,"501 Unsupported option\r\n");return;
 }
 if(!strcmp(cmd,"REST")) {
  if(!f->binary){reply(f,"504 Restart requires TYPE I or L 8\r\n");return;}
  if(!*arg){reply(f,"501 Restart offset required\r\n");return;}
  uint64_t value=0;
  for(const char *p=arg;*p;++p){if(*p<'0'||*p>'9'){reply(f,"501 Invalid offset\r\n");return;}
   /* Saturate numeric values above the supported file range; range errors
    * belong to the subsequent transfer command, not REST syntax parsing. */
   if(value<=UINT32_MAX)value=value*10+(unsigned)(*p-'0');
  }
  f->restart=value;reply(f,"350 Restart position accepted\r\n");return;
 }
 if(!strcmp(cmd,"PWD")||!strcmp(cmd,"XPWD")) {reply(f,"257 \"%s\"\r\n",f->cwd);return;}
 if(!strcmp(cmd,"TYPE")) {
  if(!strcasecmp(arg,"I")||!strcasecmp(arg,"L 8")) {f->binary=true;reply(f,"200 Binary\r\n");}
  else if(!strcasecmp(arg,"A")||!strcasecmp(arg,"A N")) {f->binary=false;reply(f,"200 ASCII; local LF line endings\r\n");}
  else reply(f,"504 Unsupported type\r\n");
  return;
 }
 if(!strcmp(cmd,"MODE")||!strcmp(cmd,"STRU")) {
  reply(f,(!strcasecmp(arg,!strcmp(cmd,"MODE")?"S":"F"))?"200 OK\r\n":"504 Unsupported\r\n");return;
 }
 if(!strcmp(cmd,"PASV")||!strcmp(cmd,"EPSV")) {
  bool epsv=!strcmp(cmd,"EPSV");
  if(*arg&&(!epsv||strcmp(arg,"1"))) {reply(f,epsv?"522 IPv4 only (1)\r\n":"501 No argument\r\n");return;}
  sockets(f);f->passive_port=f->io.listen(f->io.ctx,f->config->first,f->config->last);f->passive_at=f->now;
  if(!f->passive_port) reply(f,"425 No passive port available\r\n");
  else if(epsv) reply(f,"229 Entering Extended Passive Mode (|||%u|)\r\n",f->passive_port);
  else reply(f,"227 Entering Passive Mode (%u,%u,%u,%u,%u,%u)\r\n",f->address[0],f->address[1],f->address[2],f->address[3],f->passive_port>>8,f->passive_port&255);
  return;
 }
 bool rnfr=!strcmp(cmd,"RNFR"),rnto=!strcmp(cmd,"RNTO");
 FtpOp mutation=!strcmp(cmd,"MKD")||!strcmp(cmd,"XMKD")?FTP_MKDIR:
  !strcmp(cmd,"RMD")||!strcmp(cmd,"XRMD")?FTP_RMDIR:
  !strcmp(cmd,"DELE")?FTP_DELETE:rnto?FTP_RENAME:FTP_FS_NONE;
 if(rnfr||mutation) {
  if(!f->config->writes||!f->config->unlocked||!f->io.manage) {reply(f,"550 Writes disabled or locally locked\r\n");return;}
  if(rnto&&!rename_ready) {reply(f,"503 RNFR required immediately before RNTO\r\n");return;}
  if(!*arg||!ftp_path(f->cwd,arg,f->path)||!strcmp(f->path,"/")) {reply(f,"550 Invalid path or export root\r\n");return;}
  sockets(f);f->management=mutation;f->rename_pending=rnfr;
  f->state=rnfr?FTP_RENAME_FROM:FTP_MANAGE;return;
 }
 bool stor=!strcmp(cmd,"STOR");
 if(stor&&(!f->config->writes||!f->config->unlocked||!f->io.upload||(f->config->direct_uploads&&!f->io.open_upload))) {sockets(f);reply(f,"550 Writes disabled or locally locked\r\n");return;}
 bool up=!strcmp(cmd,"CDUP")||!strcmp(cmd,"XCUP");
 bool cwd=!strcmp(cmd,"CWD")||!strcmp(cmd,"XCWD")||up,size=!strcmp(cmd,"SIZE"),retr=!strcmp(cmd,"RETR"),list=!strcmp(cmd,"LIST")||!strcmp(cmd,"NLST")||!strcmp(cmd,"MLSD"),mdtm=!strcmp(cmd,"MDTM"),mlst=!strcmp(cmd,"MLST");
 if(!cwd&&!size&&!retr&&!list&&!stor&&!mdtm&&!mlst) {reply(f,"502 Unsupported command\r\n");return;}
 if(up) arg="..";
 if((!list&&!mlst&&!*arg)||!ftp_path(f->cwd,arg,f->path)||(stor&&!strcmp(f->path,"/"))) {if(retr||list||stor) sockets(f);reply(f,"550 Invalid or outside-root path\r\n");return;}
 /* RFC 3659 section 4.2 permits refusing SIZE rather than scanning the file
  * to count its converted wire representation. MLST Size remains local size. */
 if(size&&!f->binary) {reply(f,"550 Size unavailable for TYPE A; use TYPE I\r\n");return;}
 if((retr||stor)&&restart>UINT32_MAX){sockets(f);reply(f,"554 Restart offset out of range\r\n");return;}
 if(cwd) f->state=FTP_CWD_STAT;
 else if(size) f->state=FTP_SIZE_STAT;
 else if(mdtm)f->state=FTP_MDTM_STAT;
 else if(mlst)f->state=FTP_MLST_STAT;
 else {
  if(!f->passive_port) {reply(f,"425 Use PASV or EPSV first\r\n");return;}
  f->transfer_kind=stor?FTP_TRANSFER_UPLOAD:retr?FTP_TRANSFER_DOWNLOAD:FTP_TRANSFER_LIST;
  f->offset=(uint32_t)restart;f->machine_listing=!strcmp(cmd,"MLSD");
  f->uploading=stor;f->upload_eof=false;f->temp_owned=false;f->ascii_cr=false;f->chunk_credit=0;
  f->upload_received=f->upload_written=f->upload_synced=0;f->sync_at=f->now;f->credit=0;f->temp_attempts=0;f->temporary[0]=0;
  f->listing_single=false;
  f->state=stor?(f->config->direct_uploads?FTP_DIRECT_CREATING:FTP_UPLOAD_CHECK):(retr?FTP_RETR_STAT:FTP_LIST_STAT);f->listing_names=!strcmp(cmd,"NLST");
  f->result.transferring=true;f->transfer_queued=f->transfer_acked=0;
  f->transfer_at=f->progress=f->now;
 }
}
/* RFC 854 IAC framing precedes FTP line/UTF-8 validation (RFC 959 section 5.2).
 * No Telnet options are enabled: DO/WILL receive WONT/DONT. IP/DM and other
 * two-byte commands are consumed; ABOR itself performs cancellation. lwIP's
 * urgent-marked payload follows the normal receive path, tested with real TCP.
 * Subnegotiation is ignored with a byte bound, never stored on heap/stack. */
enum { TELNET_DATA,TELNET_IAC,TELNET_WILL,TELNET_WONT,TELNET_DO,TELNET_DONT,TELNET_SB,TELNET_SB_IAC };
static int telnet_byte(FtpSession *f,uint8_t c)
{
 switch(f->telnet_state) {
 case TELNET_DATA:if(c!=255)return 1;f->telnet_state=TELNET_IAC;return 0;
 case TELNET_IAC:
  f->telnet_state=TELNET_DATA;
  if(c==255)return 1; /* Escaped literal; still subject to UTF-8 validation. */
  if(c==251)f->telnet_state=TELNET_WILL;
  else if(c==252)f->telnet_state=TELNET_WONT;
  else if(c==253)f->telnet_state=TELNET_DO;
  else if(c==254)f->telnet_state=TELNET_DONT;
  else if(c==250){f->telnet_state=TELNET_SB;f->telnet_bytes=0;}
  return 0;
 case TELNET_WILL:case TELNET_DO:
  /* ftp_feed never consumes input while a control reply is pending. */
  f->reply[0]=(char)255;f->reply[1]=(char)(f->telnet_state==TELNET_DO?252:254);
  f->reply[2]=(char)c;f->reply_n=3;
  /* fall through */
 case TELNET_WONT:case TELNET_DONT:f->telnet_state=TELNET_DATA;return 0;
 case TELNET_SB:case TELNET_SB_IAC:
  if(++f->telnet_bytes>FTP_LINE)return -1;
  if(f->telnet_state==TELNET_SB_IAC)f->telnet_state=c==240?TELNET_DATA:TELNET_SB;
  else if(c==255)f->telnet_state=TELNET_SB_IAC;
  return 0;
 default:return -1;
 }
}
size_t ftp_feed(FtpSession *f,const uint8_t *p,size_t n)
{
 size_t used=0;
 while(used<n&&!f->dead&&!f->closing&&!f->quit_pending&&!f->reply_n) {
  uint8_t c=p[used++];f->last=f->now;
  int decoded=telnet_byte(f,c);if(decoded<0)goto malformed;if(!decoded)continue;
  if(f->cr&&c!='\n')goto malformed;
  if(c=='\n') {
   f->cr=false;
   f->line[f->line_n]=0;if(!ftp_utf8(f->line))goto malformed;command(f);erase(f->line,sizeof(f->line));f->line_n=0;break;
  }
  if(c=='\r') {f->cr=true;continue;}
  if(c<32||c==127||f->line_n>=sizeof(f->line)-1) goto malformed;
  f->line[f->line_n++]=(char)c;continue;
malformed:
  ++f->result.malformed;event(f,FTP_EVENT_MALFORMED,500);erase(f->line,sizeof(f->line));f->line_n=0;
  cleanup(f,0);reply(f,"500 Malformed or overlong line\r\n");f->closing=true;
 }
 return used;
}
void ftp_connected(FtpSession *f) {f->connected=true;f->progress=f->now;}
void ftp_data_lost(FtpSession *f)
{f->connected=false;if(f->result.transferring) {++f->result.aborts;cleanup(f,426);}else sockets(f);}
size_t ftp_upload_receive(FtpSession *f,const uint8_t *p,size_t n)
{
 if(f->state!=FTP_UPLOAD_RECEIVING||f->upload_eof||f->chunk_n||f->fs_pending||!n) return 0;
 /* Local text uses LF; RFC 959/854 NVT uses CRLF and CR-NUL. Retain one CR
  * across receive boundaries. Bare LF and malformed bare CR are preserved,
  * including a final CR at EOF. Other bytes (including UTF-8) pass unchanged.
  * Reserve space for a CR retained from the previous call, so disk jobs are
  * still <=1024 bytes. Credit counts WIRE bytes, not converted disk bytes. */
 bool pending=f->ascii_cr;
 size_t limit=FTP_CHUNK-(pending?1u:0u),out=0;
 if(n>limit)n=limit;
 if(f->binary){memcpy(f->chunk,p,n);out=n;}
 else for(size_t i=0;i<n;++i){
  uint8_t c=p[i];
  if(f->ascii_cr){
   f->ascii_cr=false;
   if(c=='\n'){f->chunk[out++]='\n';continue;}
   f->chunk[out++]='\r';
   if(c==0)continue;
  }
  if(c=='\r')f->ascii_cr=true;else f->chunk[out++]=c;
 }
 if((uint64_t)f->offset+f->upload_written+out+(f->ascii_cr?1u:0u)>FTP_UPLOAD_MAX_FILE) {cleanup(f,552);return 0;}
 f->chunk_n=out;f->chunk_credit=n+(pending?1u:0u)-(f->ascii_cr?1u:0u);
 f->upload_received+=n;f->result.received+=n;
 f->progress=f->last=f->now;return n;
}
size_t ftp_upload_credit(FtpSession *f) {size_t n=f->credit;f->credit=0;return n;}
void ftp_upload_eof(FtpSession *f) {if(f->state==FTP_UPLOAD_RECEIVING||f->state==FTP_UPLOAD_CHECKPOINT) {f->upload_eof=true;f->progress=f->last=f->now;}}
void ftp_acked(FtpSession *f,size_t n)
{
 if(n>f->transfer_queued-f->transfer_acked) {cleanup(f,426);return;}
 f->transfer_acked+=n;f->result.acked+=n;f->progress=f->last=f->now;
}
void ftp_control_lost(FtpSession *f)
{f->dead=true;f->reply_n=0;erase(f->line,sizeof(f->line));cleanup(f,0);}
void ftp_stop(FtpSession *f) {f->result.running=false;ftp_control_lost(f);}
bool ftp_session_done(const FtpSession *f)
{return (f->dead||f->closing)&&!f->reply_n&&f->state==FTP_IDLE&&!f->fs_pending;}
static int facts_line(FtpSession *f,const FtpFsResult *r,const char *name,char *out,size_t capacity)
{
 char type[16]="",size[32]="",modify[24]="",stamp[15];
 if(f->facts&1)snprintf(type,sizeof(type),"type=%s;",r->directory?"dir":"file");
 if((f->facts&2)&&!r->directory)snprintf(size,sizeof(size),"size=%lu;",(unsigned long)r->size);
 if((f->facts&4)&&r->has_time&&ftp_time_text(r->modified,stamp))snprintf(modify,sizeof(modify),"modify=%s;",stamp);
 return snprintf(out,capacity,"%s%s%s %s\r\n",type,size,modify,name);
}
/* LIST permissions describe configured application access, not POSIX ownership.
 * Directory x means traversal; FAT RDO applies to regular files, not directories.
 * A writer lock or a later storage error can still refuse a listed operation. */
static bool listing_line(FtpSession *f,const FtpFsResult *r,const char *name)
{
 int n;
 if(f->listing_names)n=snprintf((char *)f->chunk,FTP_CHUNK,"%s\r\n",name);
 else if(f->machine_listing)n=facts_line(f,r,name,(char *)f->chunk,FTP_CHUNK);
 else {
  char date[24]="??? ?? ????",stamp[15],check[15];
  /* Validate UTC first, bounding arithmetic even for malformed adapter input. */
  if(r->has_time&&ftp_time_text(r->modified,check)&&
     ftp_time_text(r->modified+(int64_t)f->config->timezone_offset_minutes*60,stamp)) {
   static const char *months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
   unsigned month=(unsigned)(stamp[4]-'0')*10+(unsigned)(stamp[5]-'0');
   unsigned day=(unsigned)(stamp[6]-'0')*10+(unsigned)(stamp[7]-'0');
   /* Six-month convention: 183 days, with one hour of clock-skew tolerance.
    * If RTC is unavailable, retain the explicit year rather than inventing now. */
   bool recent=r->has_clock&&ftp_time_text(r->observed_at,check)&&
    r->modified>=r->observed_at-183LL*86400&&r->modified<=r->observed_at+3600;
   if(recent)snprintf(date,sizeof(date),"%s %2u %.2s:%.2s",months[month-1],day,stamp+8,stamp+10);
   else snprintf(date,sizeof(date),"%s %2u  %.4s",months[month-1],day,stamp);
  }
  bool writable=f->config->writes&&f->config->unlocked&&(r->directory||!r->read_only);
  const char *mode=r->directory?(writable?"drwxrwxrwx":"dr-xr-xr-x"):(writable?"-rw-rw-rw-":"-r--r--r--");
  n=snprintf((char *)f->chunk,FTP_CHUNK,"%s 1 ftp ftp %13lu %s %s\r\n",mode,(unsigned long)r->size,date,name);
 }
 if(n<0||(size_t)n>=FTP_CHUNK)return false;
 f->chunk_n=(size_t)n;return true;
}
static void complete(FtpSession *f,FtpFsResult *r)
{
 FtpOp op=f->job;f->fs_pending=false;f->job=FTP_FS_NONE;
 uint32_t ms=f->now-f->job_at;if(ms>f->result.max_fs_ms) f->result.max_fs_ms=ms;
 if(op==FTP_SOURCE_OPEN&&!r->error)f->source=true;
 if(op==FTP_SOURCE_CLOSE)f->source=false;
 if((op==FTP_OPEN||op==FTP_DIRECT_OPEN)&&!r->error) f->file=true;
 if(op==FTP_UPLOAD_CREATE&&!r->error) {f->file=true;f->temp_owned=true;}
 if(op==FTP_UPLOAD_WRITE) {
  ++f->result.write_jobs;f->result.write_ms+=ms;
  if(r->bytes>f->write_n) {r->error=1;r->bytes=0;}
  if(f->prefix_write)f->result.prefix_copied+=r->bytes;
  else {f->upload_written+=r->bytes;f->result.written+=r->bytes;}
  if(!r->error&&r->bytes!=f->write_n) r->error=1;
  if(!r->error) {if(!f->prefix_write)f->credit+=f->chunk_credit;f->chunk_credit=0;f->chunk_n=0;f->progress=f->last=f->now;}
 }
 if((op==FTP_UPLOAD_SYNC||(op==FTP_CLOSE&&f->uploading&&f->config->direct_uploads))&&!r->error) {
  f->result.synced+=f->upload_written-f->upload_synced;f->upload_synced=f->upload_written;f->sync_at=f->now;
 }
 if(op==FTP_UPLOAD_DROP) {f->temp_owned=false;if(r->error) ++f->result.retained_temps;}
 if(op==FTP_UPLOAD_PUBLISH) {
  /* Rename may have changed metadata before an I/O/sync error. Never unlink
   * either name after an ambiguous commit, which could destroy shared data. */
  f->temp_owned=false;
  if(r->error) ++f->result.retained_temps;else ++f->result.uploads;
 }
 if(f->state==FTP_UPLOAD_CHECK&&!f->offset&&r->error==FTP_UPLOAD_MISSING) {f->state=FTP_UPLOAD_CREATING;return;}
 if(f->state==FTP_UPLOAD_CREATING&&r->error==FTP_UPLOAD_EXISTS&&f->temp_attempts<16) {f->temporary[0]=0;return;}
 if(op==FTP_DIROPEN&&!r->error) f->dir=true;
 if(op==FTP_CLOSE) f->file=false;
 if(op==FTP_DIRCLOSE) f->dir=false;
 if(r->error) {
  if(!f->failure_result){f->failure_op=op;f->failure_result=r->error;}
  ++f->result.fs_errors;
  if(r->error!=FTP_UPLOAD_MISSING&&r->error!=FTP_UPLOAD_EXISTS&&r->error!=FTP_FS_DENIED&&r->error!=FTP_FS_BUSY&&r->error!=FTP_UPLOAD_RANGE) {++f->result.io_errors;event(f,FTP_EVENT_STORAGE_ERROR,r->error);}
  if(f->state==FTP_CLEANUP) {if(f->completion!=0) f->completion=451;return;}
  cleanup(f,r->error==FTP_UPLOAD_RANGE?554:r->error==FTP_FS_BUSY?450:r->error==FTP_FS_DENIED||r->error==FTP_UPLOAD_MISSING||r->error==FTP_UPLOAD_EXISTS?550:451);return;
 }
 if(f->state==FTP_CLEANUP) return;
 switch(f->state) {
 case FTP_UPLOAD_CHECK:
  if(r->directory) cleanup(f,550);else if(f->offset>r->size)cleanup(f,554);else f->state=f->offset?FTP_PREFIX_OPEN:FTP_UPLOAD_CREATING;
  break; /* Existing files are replaced only after successful staging. */
 case FTP_RENAME_FROM:
  if(!f->rename_pending){reply(f,"503 Rename selection cancelled\r\n");f->state=FTP_IDLE;break;}
  f->rename_pending=false;
  strcpy(f->rename_from,f->path);f->rename_ready=true;f->state=FTP_IDLE;
  reply(f,"350 Source accepted; send RNTO\r\n");break;
 case FTP_MFMT: {
  int64_t utc;char stamp[15];
  if(!ftp_fat_utc(f->fat_time,f->config->timezone_offset_minutes,&utc)||!ftp_time_text(utc,stamp)){cleanup(f,451);break;}
  reply(f,"213 Modify=%s; %s\r\n",stamp,f->path);event(f,FTP_EVENT_MANAGED,FTP_SET_TIME);f->state=FTP_IDLE;break;
 }
 case FTP_MANAGE:
  event(f,FTP_EVENT_MANAGED,(int)f->management);
  if(f->management==FTP_MKDIR) reply(f,"257 \"%s\" created\r\n",f->path);
  else reply(f,"250 File operation complete\r\n");
  f->state=FTP_IDLE;break;
 case FTP_PREFIX_OPEN:f->state=FTP_UPLOAD_CREATING;break;
 case FTP_UPLOAD_CREATING:
  if(f->source){f->prefix_remaining=f->offset;f->state=FTP_PREFIX_READ;}
  else {event(f,FTP_EVENT_UPLOAD_START,0);reply(f,"150 Opening %s upload connection\r\n",f->binary?"binary":"ASCII");f->state=FTP_UPLOAD_RECEIVING;}break;
 case FTP_PREFIX_READ:
  if(!r->bytes||r->bytes>FTP_CHUNK){cleanup(f,451);break;}
  f->chunk_n=r->bytes>f->prefix_remaining?f->prefix_remaining:r->bytes;
  memcpy(f->chunk,r->data,f->chunk_n);f->prefix_remaining-=(uint32_t)f->chunk_n;
  f->result.file_read+=r->bytes;f->state=FTP_PREFIX_WRITE;break;
 case FTP_PREFIX_WRITE:f->state=f->prefix_remaining?FTP_PREFIX_READ:FTP_PREFIX_CLOSE;break;
 case FTP_PREFIX_CLOSE:event(f,FTP_EVENT_UPLOAD_START,0);reply(f,"150 Opening binary upload connection\r\n");f->state=FTP_UPLOAD_RECEIVING;break;
 case FTP_DIRECT_CREATING:event(f,FTP_EVENT_UPLOAD_START,0);reply(f,"150 Opening %s upload connection\r\n",f->binary?"binary":"ASCII");f->state=FTP_UPLOAD_RECEIVING;break;
 case FTP_UPLOAD_TRUNCATING:f->state=FTP_UPLOAD_SYNCING;break;
 case FTP_UPLOAD_CHECKPOINT:f->state=FTP_UPLOAD_RECEIVING;break;
 case FTP_UPLOAD_RECEIVING:break;
 case FTP_UPLOAD_SYNCING:f->state=FTP_UPLOAD_CLOSING;break;
 case FTP_UPLOAD_CLOSING:if(f->config->direct_uploads){++f->result.uploads;f->state=FTP_UPLOAD_FINISHED;}else f->state=FTP_UPLOAD_PUBLISHING;break;
 case FTP_UPLOAD_PUBLISHING:f->state=FTP_UPLOAD_FINISHED;break;
 case FTP_CWD_STAT:
  if(r->directory) {strcpy(f->cwd,f->path);reply(f,"250 Directory changed\r\n");}else reply(f,"550 Not a directory\r\n");f->state=FTP_IDLE;break;
 case FTP_SIZE_STAT:
  if(r->directory) reply(f,"550 Not a file\r\n");else reply(f,"213 %lu\r\n",(unsigned long)r->size);f->state=FTP_IDLE;break;
 case FTP_MDTM_STAT: {
  char stamp[15];if(r->directory||!r->has_time||!ftp_time_text(r->modified,stamp))reply(f,"550 Modification time unavailable\r\n");else reply(f,"213 %s\r\n",stamp);
  f->state=FTP_IDLE;break;
 }
 case FTP_MLST_STAT: {
  /* Format into the session's larger control buffer, not its 1 KiB data chunk. */
  reply(f,"250-Listing\r\n ");
  int n=facts_line(f,r,f->path,f->reply+f->reply_n,sizeof(f->reply)-f->reply_n);
  if(n<0||(size_t)n>=sizeof(f->reply)-f->reply_n){f->reply_n=0;reply(f,"451 Metadata too large\r\n");}
  else {f->reply_n+=(size_t)n;reply(f,"250 End\r\n");}
  f->state=FTP_IDLE;break;
 }
 case FTP_RETR_STAT:
  if(r->directory) cleanup(f,550);else if(f->offset>r->size)cleanup(f,554);else {f->remaining=r->size-f->offset;f->state=FTP_RETR_OPEN;}break;
 case FTP_RETR_OPEN:
  if(f->offset){f->state=FTP_RETR_SEEK;break;}
  /* fall through */
 case FTP_RETR_SEEK: event(f,FTP_EVENT_DOWNLOAD_START,0);reply(f,"150 Opening %s data connection\r\n",f->binary?"binary":"ASCII");f->state=FTP_FILE_READ;break;
 case FTP_LIST_STAT:
  if(r->directory){f->state=FTP_LIST_OPEN;break;}
  if(f->machine_listing){cleanup(f,550);break;} /* MLSD is directory-only. */
  if(!listing_line(f,r,strrchr(f->path,'/')+1)){cleanup(f,451);break;}
  f->listing_single=true;reply(f,"150 Opening listing data connection\r\n");f->state=FTP_LIST_READ;break;
 case FTP_LIST_OPEN: reply(f,"150 Opening listing data connection\r\n");f->state=FTP_LIST_READ;break;
 case FTP_FILE_READ:
  if(r->bytes>FTP_CHUNK||r->bytes>f->remaining||(!r->bytes&&f->remaining)) {cleanup(f,451);break;}
  f->chunk_n=0;
  if(f->binary){memcpy(f->chunk,r->data,r->bytes);f->chunk_n=r->bytes;}
  else for(size_t i=0;i<r->bytes;++i){
   uint8_t c=r->data[i];
   if(c=='\n'||c=='\r'){f->chunk[f->chunk_n++]='\r';f->chunk[f->chunk_n++]=c=='\n'?'\n':0;}
   else f->chunk[f->chunk_n++]=c;
  }
  f->remaining-=r->bytes;f->result.file_read+=r->bytes;break;
 case FTP_LIST_READ:
  if(r->end) {f->state=FTP_FINISH;break;}
  if(!memchr(r->name,0,sizeof(r->name))||!ftp_name(r->name)) {++f->result.skipped_entries;break;}
  if(!listing_line(f,r,r->name))cleanup(f,451);
  break;
 default:break;
 }
}
void ftp_tick(FtpSession *f,uint32_t now)
{
 f->now=now;
 if(f->fs_pending) {if(f->io.poll(f->io.fs_ctx,&poll_result)) complete(f,&poll_result);}
 if(!f->result.session&&!f->fs_pending) {if(!f->result.running) f->result.stopped=true;return;}
 if(f->reply_n&&f->io.control(f->io.ctx,f->reply,f->reply_n)) {erase(f->reply,sizeof(f->reply));f->reply_n=0;}
 if(f->result.session&&!f->dead&&!f->closing&&now-f->last>=300000u&&!f->result.transferring) {reply(f,"421 Idle timeout\r\n");f->quit_pending=false;f->closing=true;cleanup(f,0);}
 if(f->passive_port&&f->state==FTP_IDLE&&now-f->passive_at>=15000u) sockets(f);
 if(f->result.transferring&&f->state!=FTP_CLEANUP&&((!f->connected&&now-f->passive_at>=15000u)||now-f->progress>=60000u)) {++f->result.aborts;cleanup(f,f->connected?426:425);}
 if(f->fs_pending) return;
 if(f->state==FTP_CLEANUP) {
  if(f->source){job(f,FTP_SOURCE_CLOSE);return;}
  if(f->file) {job(f,FTP_CLOSE);return;}
  if(f->dir) {job(f,FTP_DIRCLOSE);return;}
  if(f->temp_owned) {job(f,FTP_UPLOAD_DROP);return;}
  if(f->reply_n) return;
  if(f->completion==226) reply(f,"426 Transfer aborted\r\n226 Abort complete\r\n");
  else if(f->completion&&f->failure_result) reply(f,"%d Filesystem failure (operation %u, result %d)\r\n",f->completion,(unsigned)f->failure_op,f->failure_result);
  else if(f->completion) reply(f,"%d Operation failed\r\n",f->completion);
  f->failure_op=FTP_FS_NONE;f->failure_result=0;
  if(f->result.transferring) event(f,FTP_EVENT_TRANSFER_FAILED,f->completion);
  f->transfer_kind=FTP_TRANSFER_NONE;f->state=FTP_IDLE;f->result.transferring=false;f->completion=0;f->uploading=false;f->upload_eof=false;f->credit=0;f->chunk_credit=0;f->ascii_cr=false;
 }
 if(f->quit_pending&&f->state==FTP_IDLE&&!f->reply_n&&!f->dead) {
  f->quit_pending=false;sockets(f);f->closing=true;reply(f,"221 Goodbye\r\n");
 }
 if(ftp_session_done(f)) {if(f->result.session)event(f,FTP_EVENT_DISCONNECTED,0);f->result.session=false;f->result.authenticated=false;if(!f->result.running) f->result.stopped=true;return;}
 if(f->reply_n||f->dead||f->closing) return;
 switch(f->state) {
 case FTP_DIRECT_CREATING:job(f,FTP_DIRECT_OPEN);break;
 case FTP_UPLOAD_TRUNCATING:job(f,FTP_UPLOAD_TRUNCATE);break;
 case FTP_UPLOAD_CHECKPOINT:job(f,FTP_UPLOAD_SYNC);break;
 case FTP_UPLOAD_CHECK:job(f,FTP_STAT);break;
 case FTP_PREFIX_OPEN:job(f,FTP_SOURCE_OPEN);break;
 case FTP_PREFIX_READ:job(f,FTP_SOURCE_READ);break;
 case FTP_PREFIX_WRITE:job(f,FTP_UPLOAD_WRITE);break;
 case FTP_PREFIX_CLOSE:job(f,FTP_SOURCE_CLOSE);break;
 case FTP_RETR_SEEK:job(f,FTP_SEEK);break;
 case FTP_UPLOAD_CREATING:
  if(!f->temporary[0]) {
   size_t dir=(size_t)(strrchr(f->path,'/')-f->path)+1;
   if(dir+12>=sizeof(f->temporary)||temp_sequence>=0x0fffffff) {cleanup(f,452);break;}
   memcpy(f->temporary,f->path,dir);
   snprintf(f->temporary+dir,sizeof(f->temporary)-dir,"F%07lX.TMP",(unsigned long)++temp_sequence);
   ++f->temp_attempts;
  }
  job(f,FTP_UPLOAD_CREATE);break;
 case FTP_UPLOAD_RECEIVING:
  if(f->config->direct_uploads&&f->upload_written>f->upload_synced&&now-f->sync_at>=5000u){f->state=FTP_UPLOAD_CHECKPOINT;job(f,FTP_UPLOAD_SYNC);}
  else if(f->chunk_n) job(f,FTP_UPLOAD_WRITE);
  else if(f->upload_eof&&f->ascii_cr){f->chunk[0]='\r';f->chunk_n=f->chunk_credit=1;f->ascii_cr=false;job(f,FTP_UPLOAD_WRITE);}
  else if(f->upload_eof) {f->state=f->config->direct_uploads?FTP_UPLOAD_TRUNCATING:FTP_UPLOAD_SYNCING;job(f,f->config->direct_uploads?FTP_UPLOAD_TRUNCATE:FTP_UPLOAD_SYNC);}
  break;
 case FTP_UPLOAD_SYNCING:job(f,FTP_UPLOAD_SYNC);break;
 case FTP_UPLOAD_CLOSING:job(f,FTP_CLOSE);break;
 case FTP_UPLOAD_PUBLISHING:job(f,FTP_UPLOAD_PUBLISH);break;
 case FTP_UPLOAD_FINISHED:
  if(!f->io.close_data(f->io.ctx,false)) break;
  f->connected=false;f->io.unlisten(f->io.ctx);f->passive_port=0;
  event(f,FTP_EVENT_TRANSFER_DONE,226);f->transfer_kind=FTP_TRANSFER_NONE;
  f->state=FTP_IDLE;f->result.transferring=false;f->uploading=false;
  ++f->result.transfers;reply(f,"226 Transfer complete\r\n");break;
 case FTP_MFMT:job(f,FTP_SET_TIME);break;
 case FTP_MANAGE:job(f,f->management);break;
 case FTP_MDTM_STAT:case FTP_MLST_STAT:case FTP_RENAME_FROM:case FTP_CWD_STAT:case FTP_SIZE_STAT:case FTP_RETR_STAT:case FTP_LIST_STAT: job(f,FTP_STAT);break;
 case FTP_RETR_OPEN:job(f,FTP_OPEN);break;
 case FTP_LIST_OPEN:job(f,FTP_DIROPEN);break;
 case FTP_FILE_READ:case FTP_LIST_READ:
  if(!f->connected) break;
  if(f->chunk_n) {
   size_t n=f->chunk_n>FTP_CHUNK?FTP_CHUNK:f->chunk_n;
   if(!f->io.data(f->io.ctx,f->chunk,n)) break;
   f->transfer_queued+=n;f->result.queued+=n;f->chunk_n-=n;
   if(f->chunk_n){memmove(f->chunk,f->chunk+n,f->chunk_n);break;}
   /* data() copied the complete chunk; start the next bounded asynchronous
    * read now rather than spending another radio-poll interval idle. */
  }
  if(f->state==FTP_LIST_READ&&f->listing_single){f->state=FTP_FINISH;break;}
  if(f->state==FTP_FILE_READ&&!f->remaining) {f->state=FTP_FINISH;break;}
  job(f,f->state==FTP_FILE_READ?FTP_READ:FTP_DIRNEXT);break;
 case FTP_FINISH:
  if(f->file) {job(f,FTP_CLOSE);break;}if(f->dir) {job(f,FTP_DIRCLOSE);break;}
  if(f->transfer_acked==f->transfer_queued&&f->io.close_data(f->io.ctx,false)) {
   f->connected=false;f->io.unlisten(f->io.ctx);f->passive_port=0;
   event(f,FTP_EVENT_TRANSFER_DONE,226);f->transfer_kind=FTP_TRANSFER_NONE;
   ++f->result.transfers;f->result.transferring=false;f->state=FTP_IDLE;reply(f,"226 Transfer complete\r\n");
  }break;
 default:break;
 }
}
