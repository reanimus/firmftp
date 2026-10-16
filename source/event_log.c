/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "event_log.h"
#include <stdio.h>
#include <string.h>
/* Byte ring headers use explicit byte copies: entries may straddle the end and
 * need not have native alignment. Stored size includes header and final LF. */
static void copy_out(const EventLog *l,size_t pos,void *out,size_t n)
{size_t first=l->capacity-pos;if(first>n)first=n;memcpy(out,l->buffer+pos,first);memcpy((char *)out+first,l->buffer,n-first);}
static void copy_in(EventLog *l,size_t pos,const void *in,size_t n)
{size_t first=l->capacity-pos;if(first>n)first=n;memcpy(l->buffer+pos,in,first);memcpy(l->buffer,(const char *)in+first,n-first);}
static size_t entry(const EventLog *l,size_t pos,uint32_t *flags)
{uint32_t h[2];copy_out(l,pos,h,sizeof(h));*flags=h[1];return h[0];}
#define LOG_FORCED 0x100u
/* Keep record metadata separate from LogLevel: devkitARM uses one-byte enums,
 * which cannot retain the forced-visibility bit used by manual diagnostics. */
static bool visible(const EventLog *l,uint32_t flags)
{return (flags&LOG_FORCED)||flags<=(uint32_t)l->level;}
static char at(const EventLog *l,size_t pos) {return l->buffer[pos%l->capacity];}
/* A display truncation marker may cut through a UTF-8 sequence. Pad only
 * the retained leading bytes, keeping both replay UTF-8 and row sizes valid. */
static void pad_utf8_cut(EventLog *l,size_t start,size_t cut)
{
 size_t first=cut;
 while(first>start&&((unsigned char)at(l,first)&0xc0)==0x80)--first;
 for(size_t i=first;i<cut;++i)l->buffer[i%l->capacity]=' ';
}
static size_t record_rows(size_t n,size_t cols)
{return n>1?(n-1+cols-1)/cols:1;}
const char *event_log_level_name(LogLevel v)
{static const char *names[]={"ERROR","WARN","INFO","DEBUG"};return (unsigned)v<=LOG_DEBUG?names[v]:"ERROR";}
void event_log_init(EventLog *l,uint64_t ms,char *buffer,size_t capacity)
{memset(l,0,sizeof(*l));l->buffer=buffer;l->capacity=capacity;l->level=l->file_level=LOG_INFO;l->ms=ms;l->initialized=buffer&&capacity>=LOG_SCROLLBACK_MIN&&capacity<=LOG_SCROLLBACK_MAX;}
void event_log_time(EventLog *l,uint64_t ms) {if(l&&ms>=l->ms)l->ms=ms;}
void event_log_levels(EventLog *l,LogLevel display,LogLevel file)
{if(l&&(unsigned)display<=LOG_DEBUG&&(unsigned)file<=LOG_DEBUG){l->level=display;l->file_level=file;}}
void event_log_level(EventLog *l,LogLevel v) {event_log_levels(l,v,v);}
static bool file_active(const EventLog *l)
{const LogFile *f=l->file;return f&&f->enabled&&!f->failed&&!f->finished&&!f->closing;}
bool event_log_enabled(const EventLog *l,LogLevel level)
{return l&&l->initialized&&(unsigned)level<=LOG_DEBUG&&(l->diagnostics_forced||level<=l->level||(file_active(l)&&level<=l->file_level));}
static size_t reserve(EventLog *l,size_t n,uint32_t flags)
{
 while(l->capacity-l->used<n) {uint32_t ignored;size_t old=entry(l,l->start,&ignored);l->start=(l->start+old)%l->capacity;l->used-=old;}
 size_t pos=l->end;uint32_t h[2]={(uint32_t)n,flags};copy_in(l,pos,h,sizeof(h));return pos;
}
static void commit(EventLog *l,size_t pos,size_t n)
{l->end=(pos+n)%l->capacity;l->used+=n;++l->next;l->rows_added+=record_rows(n-LOG_HEADER,LOG_COLUMNS);}
bool event_log_resize(EventLog *l,char *buffer,size_t capacity)
{
 if(!buffer||buffer==l->buffer||capacity<LOG_SCROLLBACK_MIN||capacity>LOG_SCROLLBACK_MAX||l->emitting)return false;
 EventLog dst;event_log_init(&dst,l->ms,buffer,capacity);dst.level=l->level;dst.file_level=l->file_level;
 for(size_t pos=l->start,left=l->used;left;) {
  uint32_t level;size_t n=entry(l,pos,&level);
  if(visible(l,level)) {
   size_t keep=n<capacity?n:capacity,to=reserve(&dst,keep,level);
   for(size_t i=LOG_HEADER;i<keep;++i)dst.buffer[(to+i)%capacity]=at(l,pos+i);
   if(keep<n){pad_utf8_cut(&dst,to+LOG_HEADER,to+keep-1);dst.buffer[(to+keep-1)%capacity]='\n';++dst.truncated;}
   commit(&dst,to,keep);
  }
  pos=(pos+n)%l->capacity;left-=n;
 }
 dst.next=l->next+1;dst.file=l->file;dst.truncated+=l->truncated;*l=dst;return true;
}
static void failure(LogFile *,const char *,int);
static void report_failure(LogFile *);
static void file_bytes(LogFile *f,const char *data,size_t n)
{
 if(!f||!f->enabled||f->failed||f->finished||f->closing)return;
 if(f->log->diagnostics) {
  if(f->log->diagnostic_file_dropped)return;
  /* Reserve room for a visible file marker, even if a snapshot overfills the
   * queue while the filesystem is busy. Normal events retain backpressure. */
  size_t free=LOG_QUEUE-(size_t)(f->queued-f->cursor);
  if(free<n+LOG_BATCH) {
   char marker[128];int length=snprintf(marker,sizeof(marker),"\n[%06llu.%03u][W] logger: Diagnostic file output truncated (queue full)\n",(unsigned long long)(f->log->ms/1000),(unsigned)(f->log->ms%1000));
   f->log->diagnostic_file_dropped=true;
   if(length>0&&(size_t)length<sizeof(marker)&&free>=(size_t)length)for(int i=0;i<length;++i)f->queue[f->queued++%LOG_QUEUE]=marker[i];
   return;
  }
 }
 while(n) {
  size_t free=LOG_QUEUE-(size_t)(f->queued-f->cursor);
  if(!free) {if(!f->io.drain||!f->io.drain(f->io.ctx)){failure(f,"file queue backpressure",-3);return;}if(f->failed||f->finished)return;continue;}
  size_t pos=(size_t)(f->queued%LOG_QUEUE),take=LOG_QUEUE-pos;
  if(take>free)take=free;
  if(take>n)take=n;
  memcpy(f->queue+pos,data,take);f->queued+=take;data+=take;n-=take;
 }
}
typedef struct {EventLog *log;uint32_t flags;size_t pos,kept;bool screen,file,active,overflow,needs_prefix;char last;const char *prefix;size_t prefix_size;} Writer;
static void screen_char(Writer *w,char c)
{
 EventLog *l=w->log;
 if(!w->active){w->pos=reserve(l,LOG_HEADER,w->flags);w->kept=0;w->overflow=false;w->active=true;l->used+=LOG_HEADER;l->end=(w->pos+LOG_HEADER)%l->capacity;}
 if(l->used==l->capacity&&l->start!=w->pos){uint32_t ignored;size_t old=entry(l,l->start,&ignored);l->start=(l->start+old)%l->capacity;l->used-=old;}
 if(l->used<l->capacity){l->buffer[l->end]=c;l->end=(l->end+1)%l->capacity;++l->used;++w->kept;}else w->overflow=true;
 if(c=='\n') {
  if(w->overflow){const char mark[]=" [display truncated]\n";size_t cut=w->pos+LOG_HEADER+w->kept-(sizeof(mark)-1);pad_utf8_cut(l,w->pos+LOG_HEADER,cut);copy_in(l,cut%l->capacity,mark,sizeof(mark)-1);++l->truncated;}
  uint32_t h[2]={(uint32_t)(w->kept+LOG_HEADER),w->flags};copy_in(l,w->pos,h,sizeof(h));
  ++l->next;l->rows_added+=record_rows(w->kept,LOG_COLUMNS);w->active=false;
 }
}
static int output_raw(void *ctx,const char *data,int n)
{
 Writer *w=ctx;EventLog *l=w->log;char clean[256];
 for(int i=0;i<n;) {
  size_t take=(size_t)(n-i);if(take>sizeof(clean))take=sizeof(clean);
  for(size_t j=0;j<take;++j){unsigned char c=(unsigned char)data[i+j];clean[j]=(c=='\n'||(c>=32&&c!=127))?(char)c:'?';if(w->screen)screen_char(w,clean[j]);}
  if(w->file)file_bytes(l->file,clean,take);
  w->last=clean[take-1];i+=(int)take;
 }
 return n;
}
static int output(void *ctx,const char *data,int n)
{
 Writer *w=ctx;
 for(int i=0;i<n;) {
  if(w->needs_prefix){output_raw(w,w->prefix,(int)w->prefix_size);w->needs_prefix=false;}
  int end=i;while(end<n&&data[end]!='\n')++end;if(end<n)++end;
  output_raw(w,data+i,end-i);w->needs_prefix=data[end-1]=='\n';i=end;
 }
 return n;
}
#if defined(__linux__) || defined(__NEWLIB__)
static ssize_t cookie_output(void *ctx,const char *data,size_t n)
{size_t done=0;while(done<n){size_t k=n-done;if(k>256)k=256;output(ctx,data+done,(int)k);done+=k;}return (ssize_t)n;}
#endif
static void formatter_failure(EventLog *l)
{
 char msg[128];int length=snprintf(msg,sizeof(msg),"[%06llu.%03u][E] logger: formatter unavailable\n",(unsigned long long)(l->ms/1000),(unsigned)(l->ms%1000));
 if(length<0||(size_t)length>=sizeof(msg))return;
 size_t n=(size_t)length,pos=reserve(l,n+LOG_HEADER,LOG_ERROR);copy_in(l,(pos+LOG_HEADER)%l->capacity,msg,n);commit(l,pos,n+LOG_HEADER);
 file_bytes(l->file,msg,n);if(l->file)l->file->urgent_through=l->file->queued;
}
void event_log_v(EventLog *l,LogLevel level,const char *component,const char *fmt,va_list ap)
{
 if(!event_log_enabled(l,level)||l->emitting)return;
 char prefix[80];int pn=snprintf(prefix,sizeof(prefix),"[%06llu.%03u][%c] %.16s: ",(unsigned long long)(l->ms/1000),(unsigned)(l->ms%1000),"EWID"[level],component);
 if(pn<0||(size_t)pn>=sizeof(prefix))return;
 Writer w={.log=l,.flags=(uint32_t)level|(l->diagnostics_forced?LOG_FORCED:0),
  .screen=l->diagnostics_forced||level<=l->level,.file=file_active(l)&&(l->diagnostics_forced||level<=l->file_level),
  .needs_prefix=true,.prefix=prefix,.prefix_size=(size_t)pn};
#if defined(__linux__) || defined(__NEWLIB__)
 cookie_io_functions_t io={.write=cookie_output};FILE *stream=fopencookie(&w,"w",io);
#else
 FILE *stream=funopen(&w,NULL,output,NULL,NULL);
#endif
 if(!stream){l->emitting=true;formatter_failure(l);l->emitting=false;return;}
 char stream_buffer[256];setvbuf(stream,stream_buffer,_IOFBF,sizeof(stream_buffer));
 l->emitting=true;
 int result=vfprintf(stream,fmt,ap);int flushed=fflush(stream);fclose(stream);
 if(w.last!='\n')output(&w,"\n",1);
 if(l->file&&level==LOG_ERROR)l->file->urgent_through=l->file->queued;
 l->emitting=false;
 if(result<0||flushed){l->emitting=true;formatter_failure(l);l->emitting=false;}
 if(l->file)report_failure(l->file);
}
bool event_log_diagnostics_begin(EventLog *l,bool force)
{if(!l||!l->initialized||l->emitting||l->diagnostics)return false;l->diagnostics=true;l->diagnostics_forced=force;l->diagnostic_file_dropped=false;return true;}
void event_log_diagnostics_end(EventLog *l) {l->diagnostics=false;l->diagnostics_forced=false;}
bool event_log_diagnostic_request(LogDiagnosticTrigger *t,bool pressed,uint32_t now)
{
 bool edge=pressed&&!t->held;t->held=pressed;
 if(!edge||(t->emitted&&(uint32_t)(now-t->last)<5000))return false;
 t->emitted=true;t->last=now;return true;
}
void event_log(EventLog *l,LogLevel level,const char *component,const char *fmt,...)
{va_list ap;va_start(ap,fmt);event_log_v(l,level,component,fmt,ap);va_end(ap);}
size_t event_log_rows(const EventLog *l,size_t cols)
{
 if(!l->initialized||!cols)return 0;
 size_t rows=0;
 for(size_t pos=l->start,left=l->used;left;) {uint32_t level;size_t n=entry(l,pos,&level);if(visible(l,level))rows+=record_rows(n-LOG_HEADER,cols);pos=(pos+n)%l->capacity;left-=n;}
 return rows;
}
void event_log_view(const EventLog *l,size_t offset,size_t rows,size_t cols,char *out,size_t stride)
{
 if(!cols||stride<=cols)return;
 for(size_t i=0;i<rows;++i){memset(out+i*stride,' ',cols);out[i*stride+cols]=0;}
 size_t total=event_log_rows(l,cols);if(offset>total)offset=total;
 size_t end=total-offset,start=end>rows?end-rows:0,pad=rows-(end-start),row=0;
 for(size_t pos=l->start,left=l->used;left;) {
  uint32_t level;size_t n=entry(l,pos,&level);
  if(visible(l,level)) {
   size_t count=record_rows(n-LOG_HEADER,cols),from=start>row?start-row:0,to=end>row?end-row:0;
   if(to>count)to=count;
   for(size_t r=from;r<to;++r){size_t off=r*cols,take=n-LOG_HEADER-1-off;if(take>cols)take=cols;char *line=out+(pad+row+r-start)*stride;copy_out(l,(pos+LOG_HEADER+off)%l->capacity,line,take);for(size_t k=0;k<take;++k)if((unsigned char)line[k]>=127)line[k]='?';}
   row+=count;
  }
  pos=(pos+n)%l->capacity;left-=n;
 }
}
static void failure(LogFile *f,const char *where,int result)
{
 f->failed=true;f->closing=true;
 f->error_where=where;f->error_result=result;f->report_error=true;report_failure(f);
}
static void report_failure(LogFile *f)
{
 if(f->report_error&&!f->log->emitting){f->report_error=false;event_log(f->log,LOG_ERROR,"log file","%s failed (result %d); SD logging stopped, screen remains active",f->error_where,f->error_result);}
}
void log_file_init(LogFile *f,EventLog *l,const LogIo *io,bool enabled,uint32_t now)
{
 memset(f,0,sizeof(*f));f->log=l;f->io=*io;f->enabled=enabled;f->last_sync=f->last_write=now;l->file=f;
 /* Replay retained early-boot entries once, before attaching normal producers. */
 for(size_t pos=l->start,left=l->used;enabled&&left;) {
  uint32_t level;size_t n=entry(l,pos,&level);
  if((level&LOG_FORCED)||(level&~LOG_FORCED)<=(uint32_t)l->file_level)
   for(size_t i=LOG_HEADER;i<n;++i){char c=at(l,pos+i);file_bytes(f,&c,1);}
  if(level==LOG_ERROR)f->urgent_through=f->queued;
  pos=(pos+n)%l->capacity;left-=n;
 }
}
bool log_file_rotate_config(LogFile *f,size_t bytes,unsigned count,const char *identity)
{
 if(f->pending||f->opened||bytes<LOG_FILE_MIN_BYTES||bytes>LOG_FILE_MAX_BYTES||
    !count||count>LOG_FILE_MAX_COUNT||!identity||strlen(identity)>80)return false;
 f->max_bytes=bytes;f->keep_files=count;f->identity=identity;f->phase=1;return true;
}
void log_file_finish(LogFile *f) {f->closing=true;}
bool log_file_idle(const LogFile *f) {return !f->pending;}
/* No filesystem mutation until every occupied slot has a recognized header.
 * On restart, gaps from an interrupted rename chain are accepted. */
static bool rotation_op(LogFile *f,LogOp *op)
{
 if(f->phase==1) {
  if(f->scan<LOG_FILE_MAX_COUNT){f->slot=f->scan;*op=LOG_CHECK;return true;}
  f->phase=2;f->scan=LOG_FILE_MAX_COUNT;
 }
 if(f->phase==2) {
  while(f->scan>=f->keep_files) {
   unsigned slot=f->scan-1;
   if(f->present&(UINT32_C(1)<<slot)){f->slot=slot;*op=LOG_REMOVE;return true;}
   --f->scan;
  }
  f->phase=3;f->rename_slot=(int)f->keep_files-2;
 }
 if(f->phase==3) {
  while(f->rename_slot>=0) {
   if(f->present&(UINT32_C(1)<<f->rename_slot)){f->slot=(unsigned)f->rename_slot;*op=LOG_RENAME;return true;}
   --f->rename_slot;
  }
  f->phase=0;f->slot=0;f->bytes=0;f->header_written=false;f->header_sync=false;++f->rotations;
 }
 return false;
}
void log_file_tick(LogFile *f,uint32_t now,bool flush)
{
 report_failure(f);
 if(!f->enabled||f->finished) return;
 if(f->pending) {
  int error=0;size_t n=0;
  if(!f->io.poll(f->io.ctx,&error,&n)) {if((uint32_t)(now-f->start)>=5000) f->io.timeout(f->io.ctx);return;}
  f->pending=false;
  if(f->op==LOG_CHECK||f->op==LOG_REMOVE||f->op==LOG_RENAME) {
   if(error||(f->op==LOG_CHECK&&n>1)){failure(f,"rotation",error?error:-4);f->finished=true;return;}
   uint32_t bit=UINT32_C(1)<<f->slot;
   if(f->op==LOG_CHECK){if(n)f->present|=bit;else f->present&=~bit;++f->scan;}
   else if(f->op==LOG_REMOVE){f->present&=~bit;--f->scan;}
   else {f->present=(f->present&~bit)|(bit<<1);--f->rename_slot;}
  } else if(f->op==LOG_OPEN) {
   if(!f->keep_files&&error==f->io.exists&&++f->slot<1000) return;
   if(error) {failure(f,"create",error);f->finished=true;return;}
   f->opened=true;f->dirty=true;
  } else if(f->op==LOG_WRITE||f->op==LOG_HEADER_WRITE) {
   if(error||n!=f->batch_size) failure(f,"write",error?error:-1);
   else {
    f->bytes+=n;f->last_write=now;f->dirty=true;
    if(f->op==LOG_HEADER_WRITE){f->header_written=true;f->header_sync=true;}
    else f->cursor=f->next_cursor;
   }
  } else if(f->op==LOG_SYNC) {
   if(error) failure(f,"sync",error);else {f->dirty=false;f->header_sync=false;f->last_sync=now;f->synced_cursor=f->sync_cursor;}
  } else {
   if(error) failure(f,"close",error);
   f->opened=false;
   if(f->rotate_close&&!f->failed) {f->rotate_close=false;f->phase=1;f->scan=0;f->present=0;}
   else {
    f->finished=true;
    if(!error&&!f->failed) event_log(f->log,LOG_DEBUG,"log file","Closed successfully (%lu bytes)",(unsigned long)f->bytes);
    return;
   }
  }
 }
 LogOp op;size_t size=0;
 if(f->failed) {if(!f->opened){f->finished=true;return;}op=LOG_CLOSE;}
 else if(f->phase&&rotation_op(f,&op)) {}
 else if(!f->opened) op=LOG_OPEN;
 else if(f->keep_files&&!f->header_written) {
  int n=snprintf(f->batch,sizeof(f->batch),LOG_FILE_MAGIC "# build=%s\n",f->identity);
  if(n<0||(size_t)n>=sizeof(f->batch)){failure(f,"header",-4);return;}
  size=(size_t)n;op=LOG_HEADER_WRITE;
 } else if(f->header_sync) {op=LOG_SYNC;f->sync_cursor=f->cursor;}
 else {
  bool urgent=f->urgent_through>f->synced_cursor;
  size=(size_t)(f->queued-f->cursor);if(size>sizeof(f->batch))size=sizeof(f->batch);
  size_t limit=f->keep_files?f->max_bytes:LOG_FILE_LIMIT;
  if(f->keep_files&&size&&f->bytes>=limit) {
   size=0;
   if(f->dirty){op=LOG_SYNC;f->sync_cursor=f->cursor;}
   else {op=LOG_CLOSE;f->rotate_close=true;}
  } else {
   if(f->keep_files&&size>limit-f->bytes)size=limit-f->bytes;
   for(size_t i=0;i<size;++i)f->batch[i]=f->queue[(f->cursor+i)%LOG_QUEUE];
   uint64_t cursor=f->cursor+size;
   if(size&&size>limit-f->bytes) {failure(f,"FAT file-size limit",-2);op=LOG_CLOSE;size=0;}
   else if(f->dirty&&((urgent&&f->cursor>=f->urgent_through)||((f->closing||flush)&&!size)||(uint32_t)(now-f->last_sync)>=5000)) {op=LOG_SYNC;size=0;f->sync_cursor=f->cursor;}
   else if(size&&(urgent||flush||f->closing||size>=LOG_BATCH||(uint32_t)(now-f->last_write)>=2000)) {op=LOG_WRITE;f->next_cursor=cursor;}
   else if(f->closing&&!size) {op=LOG_CLOSE;size=0;}
   else return;
  }
 }
 if(f->io.begin(f->io.ctx,op,f->slot,f->batch,size)) {f->op=op;f->batch_size=size;f->pending=true;f->start=now;}
}
