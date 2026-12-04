"""Exercise production severity policy, including native progress callbacks."""
from pathlib import Path
import os
import re
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]

class ServiceLog(unittest.TestCase):
    def test_levels_and_customer_events(self):
        names = ''
        for path, prefix in [('source/sdio/sdio.c', 'sdio'), ('source/radio/radio.c', 'radio'), ('source/security/wifi_session.c', 'wifi')]:
            source = (ROOT / path).read_text()
            for suffix in ('error', 'stage'):
                names += re.search(r'const char \*' + prefix + '_' + suffix + r'_name\([^)]*\)\s*\{.*?^\}', source, re.S | re.M).group() + '\n'
        main = (ROOT / 'source/arm11/main.c').read_text()
        stages = main[main.index('static void stage_level('):main.index('static const char *model_name(')]
        callbacks = main[main.index('static void radio_stage('):main.index('// Native progress, logging')]
        program = r'''
#include <assert.h>
#include <string.h>
#include "service_log.h"
#include "app_lifecycle.h"
#include "net_ip.h"
static const NetIpResult ip={.lease={192,0,2,1}};
const NetIpResult *net_ip_result(void) {return &ip;}
static FtpConfig config={.port=2121,.root="sd:/Shared files/"};
const FtpConfig *ftp_native_config(void) {return &config;}
static EventLog runtime_log;
static char history[32768],view[22][513];
static const char *platform_stage;
static uint32_t ui_stage_result;
static uint64_t elapsed_ticks;
static AppLifecycle lifecycle;
static unsigned platform_ticks_per_ms(void) {return 1;}
static void status_printf(const char *format,...) {(void)format;}
''' + names + stages + callbacks + r'''
static void reset(LogLevel level) {event_log_init(&runtime_log,0,history,sizeof(history));event_log_level(&runtime_log,level);}
static bool contains(const char *s) {
 event_log_view(&runtime_log,0,22,512,&view[0][0],513);
 for(unsigned i=0;i<22;++i){view[i][512]=0;if(strstr(view[i],s))return true;}return false;
}
int main(void) {
 const char *sensitive[]={"sd:/","sd:/3DS/","sd:/LuMa/","sd:/3ds/FirmFTP/","sd:/3ds/firmftp/subdir/","sd:/luma/Payloads/"};
 for(unsigned i=0;i<sizeof(sensitive)/sizeof(*sensitive);++i)assert(ftp_root_sensitive(sensitive[i]));
 assert(!ftp_root_sensitive("sd:/ftp/")&&!ftp_root_sensitive("sd:/3ds/firmftp-other/"));
 assert(!ftp_root_sensitive("sd:/luma/shared/")&&!ftp_root_sensitive("nand:/"));
 reset(LOG_INFO);
 radio_stage(SDIO_STAGE_HOST);network_stage(RADIO_HTC_READY);
 preflight_stage(WIFI_EAPOL_WAIT);preflight_stage(WIFI_DHCP_WAIT);preflight_stage(WIFI_DHCP_BOUND);
 assert(!runtime_log.next);
 network_stage(RADIO_SCAN);assert(contains("[I] network: Scanning"));
 preflight_stage(WIFI_CONFIGURE);assert(contains("[I] network: Connecting"));
 preflight_stage(FTP_SERVING);assert(contains("[I] network: Connected; FTP service ready at 192.0.2.1:2121"));
 log_export_root(config.root);assert(contains("[I] FTP: Export directory: sd:/Shared files/"));
 uint64_t count=runtime_log.next;preflight_stage(WIFI_GROUP_UPDATE);preflight_stage(FTP_SERVING);assert(runtime_log.next==count);
 reset(LOG_INFO);lifecycle.current.served=false;strcpy(config.root,"sd:/");log_export_root(config.root);
 assert(contains("[W] FTP: Export root may expose configuration, logs or boot files"));
 reset(LOG_ERROR);lifecycle.current.served=false;log_export_root(config.root);preflight_stage(FTP_SERVING);assert(!runtime_log.next);
 reset(LOG_DEBUG);preflight_stage(WIFI_EAPOL_WAIT);assert(contains("[D] state: EAPOL WAIT"));
 reset(LOG_INFO);stage("FAIL merely a label",1);assert(!runtime_log.next);
 stage_error("Invalid configuration",200);assert(contains("[E] state: Invalid configuration"));
 reset(LOG_INFO);service_log_attempt(&runtime_log,SDIO_OK,RADIO_OK,WIFI_CANCELLED,RADIO_OK,true,true,false);
 assert(contains("[I] network: Service stopped")&&!contains("[W]")&&!contains("[E]"));
 reset(LOG_INFO);service_log_attempt(&runtime_log,SDIO_CANCELLED,RADIO_OK,WIFI_OK,RADIO_OK,true,false,false);
 assert(contains("[I] network: Connection attempt cancelled")&&!contains("[E]"));
 reset(LOG_INFO);service_log_attempt(&runtime_log,SDIO_OK,RADIO_AP_NOT_FOUND,WIFI_OK,RADIO_OK,true,false,false);
 assert(contains("[I] network: Configured network unavailable"));
 reset(LOG_INFO);service_log_attempt(&runtime_log,SDIO_OK,RADIO_OK,WIFI_DISCONNECTED,RADIO_OK,true,true,false);
 assert(contains("[W] network: Network connection lost"));
 reset(LOG_INFO);service_log_attempt(&runtime_log,SDIO_OK,RADIO_OK,WIFI_AUTH_FAILED,RADIO_OK,true,false,false);
 assert(contains("[W] network: Wi-Fi authentication failed"));
 reset(LOG_INFO);service_log_attempt(&runtime_log,SDIO_OK,RADIO_OK,WIFI_DHCP_TIMEOUT,RADIO_OK,true,false,false);
 assert(contains("[W] network: No address received"));
 reset(LOG_INFO);service_log_attempt(&runtime_log,SDIO_OK,RADIO_SCAN_TIMEOUT,WIFI_OK,RADIO_OK,true,false,false);
 assert(contains("[W] network: Radio communication stalled"));
 reset(LOG_INFO);service_log_attempt(&runtime_log,SDIO_OK,RADIO_FIRMWARE_HASH,WIFI_OK,RADIO_OK,true,false,false);
 assert(contains("[E] network: Connection stopped"));
 reset(LOG_INFO);service_log_attempt(&runtime_log,SDIO_OK,RADIO_OK,WIFI_CANCELLED,RADIO_OK,false,true,false);
 assert(contains("[E] network: Service stopped"));
 for(unsigned type=FTP_EVENT_CONNECTED;type<=FTP_EVENT_STORAGE_ERROR;++type) {
  reset(LOG_DEBUG);FtpEvent e={.type=(FtpEventType)type,.session=42,.transfer=FTP_TRANSFER_UPLOAD,.bytes=123,.code=451};
  strcpy(e.path,"/folder/file %s.bin");service_log_ftp(&runtime_log,&e);
  assert(runtime_log.next==1);
  const char *level=type==FTP_EVENT_LOGIN_FAILED||type==FTP_EVENT_BUSY||type==FTP_EVENT_MALFORMED?"[W]":type==FTP_EVENT_STORAGE_ERROR||type==FTP_EVENT_TRANSFER_FAILED?"[E]":"[I]";
  assert(contains(level));
 }
 reset(LOG_INFO);service_log_attempt(&runtime_log,SDIO_CANCELLED,RADIO_OK,WIFI_OK,RADIO_OK,true,true,false);
 assert(contains("Service stopped")&&!contains("attempt cancelled"));
 FtpEvent connected={.type=FTP_EVENT_CONNECTED,.session=43,.peer={198,51,100,42}};
 reset(LOG_INFO);service_log_ftp(&runtime_log,&connected);
 assert(contains("[I] FTP: Client 43 connected from 198.51.100.42; awaiting login"));
 for(unsigned kind=FTP_SOCKET_LISTEN;kind<=FTP_SOCKET_CONTROL_ERROR;++kind) {
  FtpEvent socket={.type=FTP_EVENT_SOCKET,.socket=(FtpSocketEvent)kind,.session=43,.port=51000,.code=-14,.state=FTP_FILE_READ};
  bool warning=kind==FTP_SOCKET_REJECT||kind==FTP_SOCKET_DATA_ERROR||kind==FTP_SOCKET_CONTROL_ERROR;
  reset(LOG_INFO);service_log_ftp(&runtime_log,&socket);assert(runtime_log.next==(warning?1u:0u));
  reset(LOG_DEBUG);service_log_ftp(&runtime_log,&socket);assert(contains(warning?"[W]":"[D]")&&contains("port 51000; result -14"));
 }
 FtpEvent e={.type=FTP_EVENT_TRANSFER_DONE,.transfer=FTP_TRANSFER_LIST};
 reset(LOG_INFO);service_log_ftp(&runtime_log,&e);assert(!runtime_log.next);
 reset(LOG_DEBUG);service_log_ftp(&runtime_log,&e);assert(contains("[D]"));
 e.type=FTP_EVENT_TRANSFER_FAILED;e.transfer=FTP_TRANSFER_UPLOAD;e.code=226;
 reset(LOG_INFO);service_log_ftp(&runtime_log,&e);assert(contains("[I]")&&contains("cancelled")&&!contains("complete"));
 e.code=426;reset(LOG_INFO);service_log_ftp(&runtime_log,&e);assert(contains("[W]"));
 for(unsigned level=LOG_ERROR;level<=LOG_DEBUG;++level) {
  reset((LogLevel)level);e.type=FTP_EVENT_UPLOAD_START;strcpy(e.path,"/incoming.bin");service_log_ftp(&runtime_log,&e);
  assert(runtime_log.next==(level>=LOG_INFO?1u:0u));
 }
 return 0;
}
'''
        with tempfile.TemporaryDirectory(prefix='service-log-', dir=ROOT / 'build/host') as tmp:
            c, exe = Path(tmp) / 'test.c', Path(tmp) / 'test'
            c.write_text(program)
            subprocess.run([os.environ.get('HOST_CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I' + str(ROOT / 'include'),
                            '-I' + str(ROOT / 'libraries/tf-psa-crypto/include'), '-I' + str(ROOT / 'libraries/tf-psa-crypto/drivers/builtin/include'), '-DTF_PSA_CRYPTO_CONFIG_FILE="wifi_crypto_config.h"', str(c),
                            str(ROOT / 'source/service_log.c'), str(ROOT / 'source/ftp/ftp_config.c'), str(ROOT / 'source/event_log.c'),
                            str(ROOT / 'source/network/recovery.c'), str(ROOT / 'source/arm11/app_lifecycle.c'), '-o', str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
