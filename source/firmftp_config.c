/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "firmftp_config.h"
#include <string.h>
static void wipe(void *p,size_t n) {volatile uint8_t *q=p;while(n--) *q++=0;}
void firmftp_config_clear_key(FirmftpConfig *c)
{wipe(c->passphrase,sizeof(c->passphrase));wipe(c->pmk,sizeof(c->pmk));c->passphrase_size=0;}
static int hex(uint8_t c)
{if(c>='0'&&c<='9') return c-'0';if(c>='a'&&c<='f') return c-'a'+10;if(c>='A'&&c<='F') return c-'A'+10;return -1;}
static bool append(char *b,size_t capacity,const char *line,size_t n)
{size_t used=strlen(b);if(used+n+1>=capacity) return false;memcpy(b+used,line,n);b[used+n]='\n';b[used+n+1]=0;return true;}
bool firmftp_config(const uint8_t *data,size_t n,FirmftpConfig *out)
{
 if(!out) return false;
 memset(out,0,sizeof(*out));if(!data||!n||n>FF_CONFIG_MAX) return false;
 /* Legacy Wi-Fi parser has no storage ownership; its root field stays a
  * compatibility constant. Only the FTP configuration owns the real root. */
 FirmftpConfig c={.log_level=LOG_INFO,.log_scrollback_bytes=LOG_SCROLLBACK_DEFAULT,.log_file_max_bytes=LOG_FILE_DEFAULT_BYTES,.log_keep_files=LOG_FILE_DEFAULT_COUNT};char wifi[512]="schema=m3-preflight-v1\nwifi_auth=passphrase\nexport_root=sd:/ftp/\n",ftp[512]="schema=m4-v1\n";
 bool schema=false,key=false,ok=false,level_seen=false,display_level_seen=false,file_level_seen=false,file_seen=false,scroll_seen=false,max_seen=false,keep_seen=false,fat_seen=false;
 for(size_t pos=0;pos<n;) {
  size_t end=pos;while(end<n&&data[end]!='\n') ++end;
  size_t len=end-pos;if(len&&data[pos+len-1]=='\r') --len;
  const char *line=(const char *)data+pos;pos=end<n?end+1:end;
  if(len>127) goto done;
  for(size_t i=0;i<len;++i) if((uint8_t)line[i]<32||(uint8_t)line[i]==127) goto done;
  if(!len||line[0]=='#') continue;
  const char *eq=memchr(line,'=',len);if(!eq) goto done;
  size_t kn=(size_t)(eq-line),vn=len-kn-1;const uint8_t *v=(const uint8_t *)eq+1;
#define IS(s) (kn==sizeof(s)-1&&!memcmp(line,s,kn))
  if(IS("schema")) {if(schema||vn!=10||memcmp(v,"firmftp-v1",10)) goto done;schema=true;}
  else if(IS("wifi_passphrase")) {
   if(key||vn<8||vn>63) goto done;
   for(size_t i=0;i<vn;++i) if(v[i]>126) goto done;
   memcpy(c.passphrase,v,vn);c.passphrase_size=vn;key=true;
  } else if(IS("wifi_pmk")) {
   if(key||vn!=64) goto done;
   for(unsigned i=0;i<32;++i) {int a=hex(v[i*2]),b=hex(v[i*2+1]);if(a<0||b<0) goto done;c.pmk[i]=(uint8_t)(a*16+b);}
   c.raw_pmk=true;key=true;
  } else if(IS("timezone_offset_minutes")) {
   bool *seen=&fat_seen;
   if(*seen||!vn)goto done;
   *seen=true;bool minus=v[0]=='-';size_t i=minus?1:0;int64_t value=0,limit=840;
   if(i==vn)goto done;
   for(;i<vn;++i){if(v[i]<'0'||v[i]>'9'||value>(limit-(v[i]-'0'))/10)goto done;value=value*10+v[i]-'0';}
   if(minus)value=-value;
   c.ftp.timezone_offset_minutes=(int)value;
  }
  else if(IS("export_root")) {if(!append(ftp,sizeof(ftp),line,len)) goto done;}
  else if(IS("log_scrollback_bytes")) {
   if(scroll_seen||!vn)goto done;
   scroll_seen=true;size_t value=0;
   for(size_t i=0;i<vn;++i){if(v[i]<'0'||v[i]>'9'||value>(LOG_SCROLLBACK_MAX-(v[i]-'0'))/10)goto done;value=value*10+v[i]-'0';}
   if(value<LOG_SCROLLBACK_MIN||value>LOG_SCROLLBACK_MAX)goto done;
   c.log_scrollback_bytes=value;
  }
  else if(IS("log_file_max_bytes")||IS("log_keep_files")) {
   bool maximum=IS("log_file_max_bytes");bool *seen=maximum?&max_seen:&keep_seen;
   size_t value=0,limit=maximum?LOG_FILE_MAX_BYTES:LOG_FILE_MAX_COUNT;
   if(*seen||!vn)goto done;
   *seen=true;
   for(size_t i=0;i<vn;++i){if(v[i]<'0'||v[i]>'9'||value>(limit-(v[i]-'0'))/10)goto done;value=value*10+v[i]-'0';}
   if(value<(maximum?LOG_FILE_MIN_BYTES:1)||value>limit)goto done;
   if(maximum)c.log_file_max_bytes=value;else c.log_keep_files=(unsigned)value;
  }
  else if(IS("log_level")||IS("log_display_level")||IS("log_file_level")) {
   bool *seen=IS("log_level")?&level_seen:IS("log_display_level")?&display_level_seen:&file_level_seen;
   LogLevel *level=IS("log_level")?&c.log_level:IS("log_display_level")?&c.log_display_level:&c.log_file_level;
   if(*seen) goto done;
   *seen=true;
   if(vn==5&&!memcmp(v,"error",5)) *level=LOG_ERROR;
   else if(vn==4&&!memcmp(v,"warn",4)) *level=LOG_WARN;
   else if(vn==4&&!memcmp(v,"info",4)) *level=LOG_INFO;
   else if(vn==5&&!memcmp(v,"debug",5)) *level=LOG_DEBUG;
   else goto done;
  } else if(IS("log_file")||IS("allow_log_write")) {
   if(file_seen||vn!=1||(v[0]!='0'&&v[0]!='1')) goto done;
   file_seen=true;c.log_file=v[0]=='1';
  }
  else if(IS("ssid")||IS("scan_ssid_hex")||IS("firmware_profile")) {
   if(!append(wifi,sizeof(wifi),line,len)) goto done;
  } else if(IS("mode")||IS("username")||IS("password")||IS("port")||IS("passive_first")||IS("passive_last")||IS("max_sessions")||IS("allow_writes")||IS("upload_mode")) {
   if(!append(ftp,sizeof(ftp),line,len)) goto done;
  } else goto done;
#undef IS
 }
 int fat_offset=c.ftp.timezone_offset_minutes;
 if(!schema||!key||wifi_parse_config(wifi,strlen(wifi),&c.wifi)||!ftp_config((const uint8_t *)ftp,strlen(ftp),&c.ftp)) goto done;
 c.ftp.timezone_offset_minutes=fat_offset;
 if(!display_level_seen)c.log_display_level=c.log_level;
 if(!file_level_seen)c.log_file_level=c.log_level;
 c.wifi.allow_log_write=c.log_file;
 c.wifi.plaintext_credentials=!c.raw_pmk;*out=c;ok=true;
done:
 wipe(&c,sizeof(c));wipe(wifi,sizeof(wifi));wipe(ftp,sizeof(ftp));return ok;
}
