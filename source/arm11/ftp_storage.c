/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "types.h"
#include "fs.h"
#include "drivers/pxi.h"
#include "drivers/cache.h"
#include "ipc_handler.h"
#include "ftp.h"
#include "ftp_time.h"
#include "clock_native.h"
#include "ftp_memory.h"
#include "log_native.h"
#include "platform.h"
#include "wifi_auth.h"
#include <string.h>
#include <stdio.h>
#include <strings.h>
typedef struct {
 alignas(32) char path[FTP_PATH+FTP_ROOT_MAX+4];
 alignas(32) char temporary[FTP_PATH+FTP_ROOT_MAX+4];
 alignas(32) char backup[FTP_PATH+FTP_ROOT_MAX+4];
 alignas(32) FILINFO info;
 alignas(32) uint8_t data[FTP_CHUNK];
 alignas(32) uint32_t handle;
 alignas(32) uint32_t count;
 /* Private ARM11 state must not share the ARM9-written count cache line. */
 alignas(32) uint32_t file;
 uint32_t dir,source;FtpOp op;bool completed;u32 completion;
} Storage;
static_assert(offsetof(Storage,file)>=offsetof(Storage,count)+32,"IPC count line must exclude private state");
static_assert(offsetof(Storage,count)>=offsetof(Storage,handle)+32,"IPC handle needs its own cache line");
static FTP_WORK Storage storage[FTP_MAX_SESSIONS];
static FTP_WORK FtpIo ios[FTP_MAX_SESSIONS];
static Storage *owner;
/* One serialized application caller; no callbacks while canonicalizing. */
static FTP_WORK char canonical[FTP_PATH];
static FTP_WORK FtpConfig config;
static bool workspace_initialized;
static bool begin(void *ctx,FtpOp op,const char *path)
{
 Storage *s=ctx;if(owner) return false;
 /* Defense at the filesystem boundary: only canonical virtual paths resolve
  * within the validated configured root. FAT has no symbolic links; trailing-dot/space/drive aliases
  * are rejected by the same resolver used for every operation. */
 if(!ftp_path("/",path,canonical)||strcmp(path,canonical)) platform_fault("FTP_PATH_INVARIANT");
 snprintf(s->path,sizeof(s->path),"sdmc:%.*s%s",(int)strlen(config.root)-4,config.root+3,!strcmp(path,"/")&&strlen(config.root)>4?"":path);
 u32 cmd=0,args[6]={0},n=0;
 switch(op) {
 case FTP_STAT:cmd=IPC_CMD9_FSTAT;args[0]=(u32)s->path;args[1]=sizeof(s->path);args[2]=(u32)&s->info;args[3]=sizeof(s->info);n=4;break;
 case FTP_OPEN:case FTP_SOURCE_OPEN:case FTP_DIROPEN:
  cmd=op!=FTP_DIROPEN?IPC_CMD9_FOPEN:IPC_CMD9_FOPEN_DIR;
  args[0]=(u32)s->path;args[1]=sizeof(s->path);args[2]=(u32)&s->handle;args[3]=32;args[4]=FA_READ|FA_OPEN_EXISTING;n=op!=FTP_DIROPEN?5:4;break;
 case FTP_READ:case FTP_SOURCE_READ:cmd=IPC_CMD9_FREAD;args[0]=(u32)s->data;args[1]=sizeof(s->data);args[2]=(u32)&s->count;args[3]=32;args[4]=op==FTP_SOURCE_READ?s->source:s->file;n=5;break;
 case FTP_DIRNEXT:cmd=IPC_CMD9_FREAD_DIR;args[0]=(u32)&s->info;args[1]=sizeof(s->info);args[2]=(u32)&s->count;args[3]=32;args[4]=s->dir;args[5]=1;n=6;break;
 case FTP_UPLOAD_TRUNCATE:cmd=IPC_CMD9_FTRUNCATE;args[0]=s->file;n=1;break;
 case FTP_UPLOAD_SYNC:cmd=IPC_CMD9_FSYNC;args[0]=s->file;n=1;break;
 case FTP_CLOSE:case FTP_SOURCE_CLOSE:cmd=IPC_CMD9_FCLOSE;args[0]=op==FTP_SOURCE_CLOSE?s->source:s->file;n=1;break;
 case FTP_DIRCLOSE:cmd=IPC_CMD9_FCLOSE_DIR;args[0]=s->dir;n=1;break;
 default:platform_fault("FTP_FS_OP");
 }
 s->op=op;s->count=0;
 if(!PXI_beginCmd(cmd,args,n)) return false;
 owner=s;return true;
}
static bool seek(void *ctx,uint32_t offset)
{
 Storage *s=ctx;if(owner)return false;
 u32 args[]={s->file,offset};if(!PXI_beginCmd(IPC_CMD9_FLSEEK,args,2))return false;
 s->op=FTP_SEEK;owner=s;return true;
}
static bool upload(void *ctx,FtpOp op,const char *path,const char *temp,const uint8_t *data,size_t bytes)
{
 Storage *s=ctx;if(owner) return false;
 const char *leaf=strrchr(temp,'/'),*final_leaf=strrchr(path,'/');
 if(!config.writes||!config.unlocked||!ftp_path("/",path,canonical)||strcmp(path,canonical)||
    bytes>FTP_CHUNK||(!(config.direct_uploads&&op==FTP_UPLOAD_WRITE)&&
    (!leaf||!final_leaf||leaf-temp!=final_leaf-path||memcmp(temp,path,(size_t)(leaf-temp)+1)||
    !ftp_upload_temp_name(leaf+1)||strlen(temp)>=FTP_PATH))) platform_fault("FTP_UPLOAD_INVARIANT");
 snprintf(s->path,sizeof(s->path),"sdmc:%.*s%s",(int)strlen(config.root)-4,config.root+3,path);
 snprintf(s->temporary,sizeof(s->temporary),"sdmc:%.*s%s",(int)strlen(config.root)-4,config.root+3,temp);
 u32 cmd=0,args[6]={0},n=0;
 switch(op) {
 case FTP_UPLOAD_CREATE:
  cmd=IPC_CMD9_FOPEN;args[0]=(u32)s->temporary;args[1]=sizeof(s->temporary);
  args[2]=(u32)&s->handle;args[3]=32;args[4]=FA_WRITE|FA_CREATE_NEW;n=5;break;
 case FTP_UPLOAD_WRITE:
  memcpy(s->data,data,bytes);cmd=IPC_CMD9_FWRITE;args[0]=(u32)s->data;args[1]=bytes;
  args[2]=(u32)&s->count;args[3]=32;args[4]=s->file;n=5;break;
 case FTP_UPLOAD_PUBLISH:
  strcpy(s->backup,s->temporary);strrchr(s->backup,'/')[1]='B';
  cmd=IPC_CMD9_FREPLACE;args[0]=(u32)s->temporary;args[1]=sizeof(s->temporary);
  args[2]=(u32)s->path;args[3]=sizeof(s->path);args[4]=(u32)s->backup;args[5]=sizeof(s->backup);n=6;break;
 case FTP_UPLOAD_DROP:
  cmd=IPC_CMD9_FUNLINK;args[0]=(u32)s->temporary;args[1]=sizeof(s->temporary);n=2;break;
 default:platform_fault("FTP_UPLOAD_OP");
 }
 s->op=op;s->count=0;
 if(!PXI_beginCmd(cmd,args,n)) return false;
 owner=s;return true;
}
static bool manage(void *ctx,FtpOp op,const char *from,const char *to)
{
 Storage *s=ctx;if(owner)return false;
 
 if(!config.writes||!config.unlocked||!ftp_path("/",from,canonical)||strcmp(from,canonical)||!strcmp(from,"/")||
    !ftp_path("/",to,canonical)||strcmp(to,canonical)||!strcmp(to,"/")) platform_fault("FTP_MANAGE_INVARIANT");
 snprintf(s->path,sizeof(s->path),"sdmc:%.*s%s",(int)strlen(config.root)-4,config.root+3,from);
 snprintf(s->temporary,sizeof(s->temporary),"sdmc:%.*s%s",(int)strlen(config.root)-4,config.root+3,to);
 u32 args[4]={(u32)s->path,sizeof(s->path),0,0},cmd,n;
 if(op==FTP_MKDIR){cmd=IPC_CMD9_FMKDIR;n=2;}
 else if(op==FTP_DELETE||op==FTP_RMDIR){cmd=IPC_CMD9_FREMOVE;args[2]=op==FTP_RMDIR;n=3;}
 else if(op==FTP_RENAME){cmd=IPC_CMD9_FRENAME;args[2]=(u32)s->temporary;args[3]=sizeof(s->temporary);n=4;}
 else {platform_fault("FTP_MANAGE_OP");return false;}
 s->op=op;
 if(!PXI_beginCmd(cmd,args,n))return false;
 owner=s;return true;
}
static bool open_upload(void *ctx,const char *path,uint32_t offset)
{
 Storage *s=ctx;if(owner)return false;
 if(!config.writes||!config.unlocked||!config.direct_uploads||!ftp_path("/",path,canonical)||strcmp(path,canonical)||!strcmp(path,"/"))platform_fault("FTP_DIRECT_INVARIANT");
 snprintf(s->path,sizeof(s->path),"sdmc:%.*s%s",(int)strlen(config.root)-4,config.root+3,path);
 u32 args[]={(u32)s->path,sizeof(s->path),(u32)&s->handle,32,offset};
 if(!PXI_beginCmd(IPC_CMD9_FUPLOAD_OPEN,args,5))return false;
 s->op=FTP_DIRECT_OPEN;owner=s;return true;
}
static bool set_time(void *ctx,const char *path,uint32_t timestamp)
{
 Storage *s=ctx;if(owner)return false;
 
 if(!config.writes||!config.unlocked||!timestamp||!ftp_path("/",path,canonical)||strcmp(path,canonical)||!strcmp(path,"/"))platform_fault("FTP_TIME_INVARIANT");
 snprintf(s->path,sizeof(s->path),"sdmc:%.*s%s",(int)strlen(config.root)-4,config.root+3,path);
 u32 args[]={(u32)s->path,sizeof(s->path),timestamp};
 if(!PXI_beginCmd(IPC_CMD9_FUTIME,args,3))return false;
 s->op=FTP_SET_TIME;owner=s;return true;
}
static bool poll(void *ctx,FtpFsResult *out)
{
 Storage *s=ctx;u32 result;if(owner!=s)return false;
 if(s->completed){result=s->completion;s->completed=false;}else if(!PXI_pollCmd(&result))return false;
 memset(out,0,sizeof(*out));out->error=(int)result;
 if(result==RES_FR_NO_FILE||result==RES_FR_NO_PATH) out->error=FTP_UPLOAD_MISSING;
 if(result==RES_FR_INVALID_PARAMETER&&s->op==FTP_DIRECT_OPEN)out->error=FTP_UPLOAD_RANGE;
 if(result==RES_FR_EXIST) out->error=FTP_UPLOAD_EXISTS;
 if(result==RES_FR_DENIED||result==RES_FR_INVALID_NAME||result==RES_FR_WRITE_PROTECTED)out->error=FTP_FS_DENIED;
 if(result==RES_FR_LOCKED||result==RES_FR_TOO_MANY_OPEN_FILES)out->error=FTP_FS_BUSY;
 if(s->op==FTP_UPLOAD_WRITE) out->bytes=s->count;
 if(!result&&(s->op==FTP_STAT||s->op==FTP_DIRNEXT)) {
  out->read_only=!!(s->info.fattrib&AM_RDO);
  out->has_clock=clock_native_utc(&out->observed_at);
  out->has_time=ftp_fat_utc((uint32_t)s->info.fdate<<16|s->info.ftime,config.timezone_offset_minutes,&out->modified);
 }
 if(!result) switch(s->op) {
 case FTP_STAT:out->size=s->info.fsize;out->directory=!!(s->info.fattrib&AM_DIR);break;
 case FTP_DIRECT_OPEN:case FTP_UPLOAD_CREATE:case FTP_OPEN:s->file=s->handle;break;
 case FTP_SOURCE_OPEN:s->source=s->handle;break;
 case FTP_DIROPEN:s->dir=s->handle;break;
 case FTP_READ:case FTP_SOURCE_READ:out->bytes=s->count;if(s->count<=sizeof(out->data)) memcpy(out->data,s->data,s->count);else out->error=-1;break;
 case FTP_DIRNEXT:
  out->end=!s->count||!s->info.fname[0];out->directory=!!(s->info.fattrib&AM_DIR);out->size=s->info.fsize;
  if(!memchr(s->info.fname,0,sizeof(s->info.fname))||strlen(s->info.fname)>=sizeof(out->name)) out->name[0]=0;
  else strcpy(out->name,s->info.fname);
  break;
 default:break;
 }
 s->op=FTP_FS_NONE;owner=NULL;log_native_poll();return true;
}
/* Let a full log FIFO drain without consuming the FTP caller's result. The
 * ARM9 completion stays latched and its buffers stay owned until normal poll. */
bool ftp_native_storage_yield(void)
{
 if(!owner||owner->completed)return true;
 if(!PXI_pollCmd(&owner->completion))return false;
 owner->completed=true;return true;
}
void ftp_native_workspace_init(void)
{
 extern uint8_t __ftp_work_start[],__ftp_work_end[];
 /* NOLOAD needs clearing once per payload boot. On reconnect, the WPA heap
  * and lwIP pools still own allocator metadata here (and lwIP timer nodes),
  * even after all sessions are drained. Their initialized flags persist. */
 if(!workspace_initialized) {
  memset(__ftp_work_start,0,(size_t)(__ftp_work_end-__ftp_work_start));
  cleanDCacheRange(__ftp_work_start,(size_t)(__ftp_work_end-__ftp_work_start));
  workspace_initialized=true;
 }
}
/* f_stat() may echo a short alias instead of its LFN. Compare each component
 * against directory enumeration, which returns the actual long name.
 * FAT directories contain at most 65536 raw entries (FatFs MAX_DIR / 32). */
static bool root_long_name(Storage *s,const char *part)
{
 size_t parent=(size_t)(part-s->path);
 memcpy(s->temporary,s->path,parent);s->temporary[parent]=0;
 if(fOpenDir(&s->handle,s->temporary)) return false;
 bool found=false;
 for(unsigned i=0;i<65536;++i) {
  if(fReadDir(s->handle,&s->info,1,&s->count)||!s->count) break;
  if(!memchr(s->info.fname,0,sizeof(s->info.fname))) break;
  if(!strcasecmp(part,s->info.fname)) {found=(s->info.fattrib&AM_DIR)!=0;break;}
 }
 return !fCloseDir(s->handle)&&found;
}
bool ftp_native_root_check(const char *root)
{
 if(owner||!ftp_root(root)) return false;
 /* Check each component's returned long name, not just the final string.
  * Short aliases do not identify the explicitly configured long path. FAT has no links. */
 Storage *s=&storage[0];char *path=s->path;FILINFO *entry=&s->info;
 snprintf(path,sizeof(s->path),"sdmc:%s",root+3);
 if(!strcmp(root,"sd:/")) return !fStat(path,entry)&&(entry->fattrib&AM_DIR);
 for(char *part=path+6,*end=strchr(part,'/');end;part=end+1,end=strchr(part,'/')) {
  *end=0;
  if(fStat(path,entry)||!(entry->fattrib&AM_DIR)||
     !memchr(entry->fname,0,sizeof(entry->fname))||strcasecmp(part,entry->fname)) return false;
  if(!root_long_name(s,part)) return false;
  *end='/';
 }
 return true;
}
bool ftp_native_load(const FtpConfig *settings,bool (*cancel)(void))
{
 if(owner||!settings||!ftp_native_root_check(settings->root)) return false;
 ftp_native_workspace_init();
 /* Only this drained storage owner's buffers are reset for the new attempt. */
 memset(storage,0,sizeof(storage));cleanDCacheRange(storage,sizeof(storage));
 memset(ios,0,sizeof(ios));owner=NULL;
 if(cancel&&cancel()) return false;
 config=*settings;config.unlocked=false;
 for(unsigned i=0;i<FTP_MAX_SESSIONS;++i) {ios[i].fs_ctx=&storage[i];ios[i].begin=begin;ios[i].poll=poll;ios[i].upload=upload;ios[i].manage=manage;ios[i].seek=seek;ios[i].set_time=set_time;ios[i].open_upload=open_upload;}
 return true;
}
bool ftp_native_memory(void) {return config.memory;}
const FtpConfig *ftp_native_config(void) {return &config;}
const FtpIo *ftp_native_storage(unsigned i) {return i<FTP_MAX_SESSIONS?&ios[i]:NULL;}

void ftp_native_clear_credentials(void)
{
 wifi_secret_clear(config.user,sizeof(config.user));
 wifi_secret_clear(config.password,sizeof(config.password));
}

bool ftp_upload_native_unlock(void) {return ftp_upload_unlock(&config);}
