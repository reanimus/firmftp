#include "ff_wpa_port.h"
/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "types.h"
#include "fs.h"
#include "drivers/gfx.h"
#include "drivers/pxi.h"
#include "drivers/cache.h"
#include "arm11/console.h"
#include "arm11/fmt.h"
#include "arm11/drivers/mcu.h"
#include "arm11/drivers/hid.h"
#include "arm11/drivers/i2c.h"
#include "arm11/drivers/mcu_regmap.h"
#include "legacy_config.h"
#include "log_native.h"
#include "platform.h"
#include "sdio.h"
#include "radio.h"
#include "wifi_session.h"
#include "wifi_credentials.h"
#include "net_ip.h"
#include "ftp.h"
#include "ftp_memory.h"
#include "firmftp_config.h"
#include "clock_native.h"
#include "recovery.h"
#include "service_log.h"
#include "build_id.h"

enum { E_CONFIG=200, E_ROOT=202, E_SHORT_IO, E_AP_TEST=205 };
static Recovery recovery;
static bool attempt_served;
typedef struct { uint64_t started,ended,ready;uint32_t wait_ms;RecoveryAction kind; SdioError radio;RadioError boot;WifiSessionError session;bool served,clean;FtpResult ftp;uint32_t mem_high,pbuf_high,tcp_high,segments_high,auth_high; } Attempt;
static FTP_WORK Attempt attempts[RECOVERY_RECORDS];
static uint64_t attempt_started,attempt_ready;
static uint32_t attempt_wait_ms;
static RecoveryAction attempt_kind;
static RecoveryStep pending_restart;
static uint64_t attempt_count;
static unsigned attempt_kept;
static uint64_t total_uploads,total_transfers,total_written,total_synced,total_acked;
static uint32_t recovery_error;
static bool stop_requested,stop_notice;
static WifiConfig config;
static FirmftpConfig settings;
static WifiConfig absent_config;
static bool absent_substituted;
static SdioResult radio;
/* ARM11-owned PIO radio state; no DMA or cross-CPU owner. The existing
 * FCRAM arena is cleared before logging/network initialization. */
static FTP_WORK RadioTransport network;
static RadioFirmware firmware;
static WifiSession preflight;
static WifiAuth authentication;
static WifiAuthMaterial material;
static WifiCredentialResult credential_result;
/* Normal traffic with explicit PMK/plaintext credential selection. */
enum { bad_pmk_probe=0, absent_ap_probe=0 };
_Static_assert(bad_pmk_probe+absent_ap_probe<=1,"Select one diagnostic");
static uint32_t firmware_io;
static uint8_t failed_blob;
static bool bootstrap_attempted;
static bool connection_attempted;
static bool mounted, config_read_ok, storage_ready, exit_requested;
static uint32_t boot_ticks, last_ticks, refresh, previous_keys, last_down;
static uint64_t elapsed_ticks;
static uint32_t input_count;
/* Platform cache/IPC ownership remains unchanged. Separate cache lines for outputs. */
static alignas(32) unsigned char io_buffer[FF_CONFIG_MAX];
static alignas(32) FHandle handle;
static alignas(32) uint32_t io_count;
static void log_diagnostics(const char *reason,bool force);
static LogDiagnosticTrigger diagnostic_trigger;
static void log_ftp_events(void);
static void stage_level(const char *name,uint32_t code,LogLevel level)
{
    platform_stage=name;
    event_log(&runtime_log,level,"state","%s (result %lu)",name,(unsigned long)code);
    ee_printf("\x1b[7;1HStage: %-28s\nResult: %-10lu\n",name,(unsigned long)code);
}
static void stage(const char *name,uint32_t code) {stage_level(name,code,LOG_DEBUG);}
static void stage_error(const char *name,uint32_t code) {stage_level(name,code,LOG_ERROR);}
static const char *model_name(void)
{
    static const char *names[]={"3DS","3DS XL","New 3DS","2DS","New 3DS XL","New 2DS XL"};
    unsigned model=MCU_getSystemModel();
    return model<6 ? names[model]:"UNKNOWN";
}
/* Sample the complete shoulder-button chord; completing it in either order
 * counts as one press. Shutdown takes priority over a simultaneous snapshot. */
static void poll_log_controls(uint32_t keys,uint32_t ms)
{
    if(keys&KEY_START)exit_requested=true;
    if(!exit_requested&&event_log_diagnostic_request(&diagnostic_trigger,(keys&(KEY_L|KEY_R))==(KEY_L|KEY_R),ms))
        log_diagnostics("L+R buttons",true);
}
static bool pump(void)
{
    uint32_t now=platform_ticks();
    elapsed_ticks+=(uint32_t)(now-last_ticks); last_ticks=now;
    uint32_t keys=REG_HID_PAD;
    last_down=keys&~previous_keys; previous_keys=keys;
    if(last_down) ++input_count;
    clock_native_poll((uint32_t)(elapsed_ticks/platform_ticks_per_ms()));
    log_native_input(keys,last_down);
    log_native_poll();
    poll_log_controls(keys,(uint32_t)(elapsed_ticks/platform_ticks_per_ms()));
    if(keys&KEY_B) stop_requested=true;
    if((stop_requested||exit_requested)&&!stop_notice) {
        stop_notice=true;event_log(&runtime_log,LOG_INFO,"service","Stopping service");
    }
    log_ftp_events();
    if((last_down&KEY_X)&&ftp_server_result()->running) {
        bool unlocked=ftp_upload_native_unlock();
        event_log(&runtime_log,unlocked?LOG_INFO:LOG_WARN,"FTP","Local write unlock %s (%s uploads)",unlocked?"accepted":"refused",ftp_native_config()->direct_uploads?"direct":"staged");
    }
    if(platform_expired(now,refresh,250u*platform_ticks_per_ms())) {
        refresh=now;
        uint32_t ms=(uint32_t)(elapsed_ticks/platform_ticks_per_ms());
        ee_printf("\x1b[19;1HUptime: %lu.%03lu s  Heartbeat: %c\nInput edges: %lu  Keys: %03lX  \n",
            (unsigned long)(ms/1000),(unsigned long)(ms%1000),"|/-\\"[(ms/250)%4],
            (unsigned long)input_count,(unsigned long)keys);
        const TcpDiagResult *tcp=tcp_diag_result(); const NetIpResult *ip=net_ip_result();
        const FtpResult *ftp=ftp_server_result();
        if(ftp->running) {
            const FtpConfig *c=ftp_native_config();
            ee_printf("\x1b[4;1HIP: %u.%u.%u.%u:%u          \n",ip->lease[0],ip->lease[1],ip->lease[2],ip->lease[3],c->port);
            ee_printf("\x1b[10;1HFTP / trusted LAN  Writes: %-12s\nRoot: %-31.31s%s\nSessions: %u Logins: %lu Uploads: %lu\nTransfers: %lu ACKed KiB: %lu\n",c->unlocked?"ON":(c->writes?"LOCKED (X)":"OFF"),c->root,strlen(c->root)>31?"...":"   ",c->sessions,(unsigned long)ftp->logins,(unsigned long)ftp->uploads,(unsigned long)ftp->transfers,(unsigned long)(ftp->acked/1024));
        } else if(tcp->started && !tcp->stopped) {
            ee_printf("\x1b[4;1HIP: %u.%u.%u.%u:%u        \n",ip->lease[0],ip->lease[1],ip->lease[2],ip->lease[3],TCP_DIAG_PORT);
            ee_printf("\x1b[10;1HTCP: %-27s\nSeconds: %lu  Goal: >=600\nBlocks: %lu  Bytes: %lu\nACKed: %lu / %lu bytes\nTrusted LAN / memory test only\n",
                tcp->accepted ? "STREAM RUN":"RUN HOST CLIENT NOW",
                (unsigned long)(tcp->elapsed_ms/1000),(unsigned long)tcp->stream.blocks,
                (unsigned long)tcp->stream.bytes,(unsigned long)tcp->acked,(unsigned long)tcp->queued);
        }
    }
    if(exit_requested || stop_requested) return true;
    return false;
}
static void radio_stage(SdioStage s) { stage(sdio_stage_name(s),0); }
static void network_stage(RadioStage s)
{
    stage(radio_stage_name(s),0);
    if(s==RADIO_PASSIVE_SCAN) event_log(&runtime_log,LOG_INFO,"network","Scanning for configured network");
}
static void log_export_root(const char *root)
{
    event_log(&runtime_log,LOG_INFO,"FTP","Export directory: %s",root);
    if(ftp_root_sensitive(root))
        event_log(&runtime_log,LOG_WARN,"FTP","Export root may expose configuration, logs or boot files");
}
static void preflight_stage(WifiSessionStage s)
{
    if(s==FTP_SERVING) {
        if(!attempt_served) {
            attempt_ready=elapsed_ticks/platform_ticks_per_ms();
            const uint8_t *ip=net_ip_result()->lease;
            event_log(&runtime_log,LOG_INFO,"network","Connected; FTP service ready at %u.%u.%u.%u:%u",
                ip[0],ip[1],ip[2],ip[3],ftp_native_config()->port);
        }
        attempt_served=true;recovery_online(&recovery);
    }
    if(s==WIFI_CONFIGURE) event_log(&runtime_log,LOG_INFO,"network","Connecting to configured network");
    stage(wifi_stage_name(s),0);
}
static RadioError wifi_control(void *ctx,uint16_t id,const uint8_t *p,size_t n)
{ return radio_control_try(ctx,id,p,n); }
static RadioError wifi_receive(void *ctx,uint32_t timeout,uint8_t *ep,const uint8_t **p,size_t *n)
{ return radio_receive(ctx,timeout,ep,p,n); }
static RadioError wifi_transmit(void *ctx,uint8_t ep,const uint8_t *p,size_t n)
{ return radio_data_try(ctx,ep,p,n); }
static uint32_t wifi_ticks(void *ctx) { (void)ctx; return platform_ticks(); }
static bool wifi_cancel(void *ctx) { (void)ctx; return pump(); }
static bool reload_settings(void);
/* Bounded recent history; boot totals are independent of evicted records. */
static Attempt *next_attempt(void)
{
    Attempt *a=&attempts[attempt_count%RECOVERY_RECORDS];++attempt_count;
    if(attempt_kept<RECOVERY_RECORDS)++attempt_kept;
    memset(a,0,sizeof(*a));return a;
}
static const Attempt *recent_attempt(unsigned i)
{ return &attempts[(attempt_count-attempt_kept+i)%RECOVERY_RECORDS]; }
static bool record_attempt(void)
{
    const FtpResult *ftp=ftp_server_result();const NetIpResult *ip=net_ip_result();
    bool clean=!ff_wpa_heap_used()&&!ftp->running&&!ftp->session&&
        (!attempt_served||(ftp->stopped&&!ftp->io_errors&&!ftp->retained_temps))&&
        !ip->mem_used&&!ip->pbuf_used&&!ip->tcp_used&&!ip->tcp_listen_used&&!ip->tcp_seg_used;
    Attempt *a=next_attempt();
    *a=(Attempt){.started=attempt_started,.ended=elapsed_ticks/platform_ticks_per_ms(),.ready=attempt_ready,
        .wait_ms=attempt_wait_ms,.kind=attempt_kind,.radio=radio.error,.boot=network.result.error,
        .session=preflight.result.error,.served=attempt_served,.clean=clean,
        .mem_high=ip->mem_high,.pbuf_high=ip->pbuf_high,.tcp_high=ip->tcp_high,
        .segments_high=ip->tcp_seg_high,.auth_high=ff_wpa_heap_high()};
    /* Failed scans/joins never own the previous service's transfer counters. */
    if(attempt_served) {
        a->ftp=*ftp;total_uploads+=ftp->uploads;total_transfers+=ftp->transfers;
        total_written+=ftp->written;total_synced+=ftp->synced;total_acked+=ftp->acked;
    }
    event_log(&runtime_log,LOG_DEBUG,"recovery",
        "Attempt %llu ended: radio %s, scan %s, session %s; served %s, cleanup %s",
        (unsigned long long)(attempt_count-1),sdio_error_name(a->radio),radio_error_name(a->boot),wifi_error_name(a->session),
        a->served?"yes":"no",clean?"clean":"FAILED");
    log_ftp_events();
    service_log_attempt(&runtime_log,a->radio,a->boot,a->session,preflight.result.transport_error,
        clean,a->served,bad_pmk_probe||absent_ap_probe||ftp_native_memory());
    log_native_flush(false);
    return clean;
}
static bool retry_wait(RecoveryStep next)
{
    stage(next.action==RECOVERY_RESCAN?"SEEKING NETWORK":"RADIO RESTART WAIT",0);
    ee_printf("\x1b[4;1HIP: disconnected                          \n");
    ee_printf("\x1b[10;1HFTP offline / recovery pending\nWrites: LOCKED                       \n");
    uint32_t start=platform_ticks();log_native_resume();
    while(!platform_expired(platform_ticks(),start,next.wait_ms*platform_ticks_per_ms())) if(pump()) {log_native_pause();return false;}
    log_native_pause();
    attempt_wait_ms=(platform_ticks()-start)/platform_ticks_per_ms();
    return !pump();
}
static void radio_continue(const SdioLink *link,const SdioResult *id,void *ctx)
{
    (void)ctx;bootstrap_attempted=true;pending_restart=(RecoveryStep){0};
    wifi_prepare(&preflight,&config);
    RadioError e=radio_run_observed(&network,link,id,radio_profile(),&firmware,
                             absent_ap_probe ? &absent_config:&config,network_stage,
                             wifi_observe_scan,&preflight);
    uint8_t radio_mac[6];memcpy(radio_mac,preflight.mac,6);
    bool identity_known=preflight.result.mac_seen&&preflight.result.profile_known;
    bool scan_complete=e==RADIO_OK||e==RADIO_NO_NETWORKS||e==RADIO_AP_NOT_FOUND;
    if(scan_complete&&!absent_ap_probe) {
        if(link->data_clock(link->ctx)!=SDIO_OK||link->data_width(link->ctx)!=SDIO_OK) e=network.result.error=RADIO_IO;
        else if(!bad_pmk_probe&&!radio_begin_service(&network,ftp_native_memory()?TCP_DIAG_SESSION_MS:0)) e=network.result.error=RADIO_ARGUMENT;
    }
    for(;;) {
        if(!e&&!absent_ap_probe) {
            connection_attempted=true;
            uint8_t data_endpoints=0,tx_endpoint=0;
            for(unsigned i=1;i<RADIO_ENDPOINTS;++i) {
                if(network.result.endpoints[i].service>=0x101&&network.result.endpoints[i].service<=0x104) data_endpoints|=(uint8_t)(1u<<i);
                if(network.result.endpoints[i].service==0x101) tx_endpoint=(uint8_t)i;
            }
            const WifiLink live={&network,wifi_control,wifi_receive,wifi_ticks,wifi_cancel,platform_ticks_per_ms(),
                               network.result.control_endpoint,data_endpoints,wifi_transmit,tx_endpoint};
            preflight.auth=&authentication;
            bool initialized;
            if(bad_pmk_probe) {
                stage("BAD KEY RAM TEST",0);
                initialized=credential_result.device_nonce&&wifi_bad_pmk_init(&preflight,material.pmk,material.nonce);
            } else {
                initialized=wifi_auth_init(&authentication,material.pmk,material.nonce)&&net_tcp_seed(material.pmk,material.nonce);
                preflight.dhcp_probe=true;preflight.tcp_probe=ftp_native_memory();
                if(!preflight.tcp_probe) {preflight.ftp_config=ftp_native_config();preflight.ftp_storage=ftp_native_storage(0);}
            }
            preflight.ip_seed=(uint32_t)material.nonce[0]|(uint32_t)material.nonce[1]<<8|
                              (uint32_t)material.nonce[2]<<16|(uint32_t)material.nonce[3]<<24;
            wifi_secret_clear(&material,sizeof(material));
            if(initialized) {
                log_native_resume();
                (void)wifi_session_run(&preflight,&live,preflight_stage);
                log_native_pause();
            }
            else {preflight.result.error=WIFI_ARGUMENT;tcp_diag_stop();wifi_auth_clear(&authentication);}
        }
        log_native_pause();
        bool clean=record_attempt();
        if(bad_pmk_probe||absent_ap_probe||ftp_native_memory()||pump()) break;
        RecoveryStep next=recovery_next(&recovery,
            network.result.error,preflight.result.error,preflight.result.transport_error,clean);
        if(next.action==RECOVERY_STOP) break;
        if(next.action==RECOVERY_RESTART) {pending_restart=next;break;}
        if(!retry_wait(next)) break;
        attempt_started=elapsed_ticks/platform_ticks_per_ms();attempt_ready=0;attempt_served=false;attempt_kind=RECOVERY_RESCAN;
        connection_attempted=false;
        if(!reload_settings()) break;
        wifi_prepare(&preflight,&config);
        /* Same live firmware: READY is not re-emitted. Retain only its verified
         * device identity; fresh scan must select/validate the AP again. */
        memcpy(preflight.mac,radio_mac,6);preflight.result.mac_seen=identity_known;
        preflight.result.profile_known=identity_known;
        stage("RADIO RESCAN",0);
        log_native_resume();
        e=radio_rescan(&network,&config,wifi_observe_scan,&preflight);
    }
    wifi_secret_clear(radio_mac,sizeof(radio_mac));wifi_secret_clear(&material,sizeof(material));
    ftp_native_clear_credentials();wifi_secret_clear(&settings,sizeof(settings));
    wifi_secret_clear(network.rx,sizeof(network.rx));wifi_secret_clear(network.tx,sizeof(network.tx));
    wifi_secret_clear(preflight.mac,sizeof(preflight.mac));wifi_secret_clear(preflight.bssid,sizeof(preflight.bssid));
    wifi_secret_clear(preflight.ap_rsn,sizeof(preflight.ap_rsn));wifi_secret_clear(preflight.ap_rsnxe,sizeof(preflight.ap_rsnxe));
    for(unsigned i=0;i<RADIO_AP_MAX;++i) wifi_secret_clear(network.result.aps[i].bssid,6);
    wifi_secret_clear(&absent_config,sizeof(absent_config));
}
static Result read_file(const char *path,uint32_t capacity,uint32_t *size)
{
    Result res=fOpen(&handle,path,FA_READ|FA_OPEN_EXISTING);
    if(res!=RES_OK) return res;
    uint32_t n=fSize(handle);
    if(n>capacity) res=RES_OUT_OF_RANGE;
    else {
        io_count=0; res=fRead(handle,io_buffer,n,&io_count);
        if(res==RES_OK && io_count!=n) res=E_SHORT_IO;
    }
    Result closed=fClose(handle);
    if(res==RES_OK) res=closed;
    if(res==RES_OK) *size=n;
    return res;
}
static bool reload_settings(void)
{
    stage("RECONNECT CONFIG",recovery.retries+recovery.restarts);
    uint32_t n=0;Result res=read_file("sdmc:/3ds/firmftp/firmftp.ini",FF_CONFIG_MAX,&n);
    bool parsed=!res&&firmftp_config(io_buffer,n,&settings);
    wifi_secret_clear(io_buffer,sizeof(io_buffer));
    if(!parsed) {recovery_error=res?res:E_CONFIG;stage_error("FAIL RECONNECT CONFIG",recovery_error);return false;}
    clock_native_configure(settings.ftp.timezone_offset_minutes);
    bool root_changed=strcmp(settings.ftp.root,ftp_native_config()->root)!=0;
    config=settings.wifi;
    if(settings.ftp.memory||!ftp_native_load(&settings.ftp,pump)) {recovery_error=E_ROOT;stage_error("FAIL RECONNECT ROOT",recovery_error);return false;}
    if(root_changed) log_export_root(settings.ftp.root);
    stage("AUTH / DEVICE ENTROPY",0);
    bool ready=!wifi_load_credentials_native(&config,settings.raw_pmk?NULL:settings.passphrase,
        settings.passphrase_size,settings.raw_pmk?settings.pmk:NULL,&material,&credential_result,pump);
    firmftp_config_clear_key(&settings);wifi_secret_clear(&settings.ftp,sizeof(settings.ftp));
    return ready;
}
static bool storage_before(void)
{
    stage("PXI",0); PXI_init();
    stage("SD MOUNT",0);
    Result res=fMount(FS_DRIVE_SDMC);
    if(res) { stage_error("FAIL SD MOUNT",res); return false; }
    mounted=true;
    stage("CONFIG READ",0);
    uint32_t n=0;
    res=read_file("sdmc:/3ds/firmftp/firmftp.ini",FF_CONFIG_MAX,&n);
    if(res) { stage_error("FAIL CONFIG READ",res); return false; }
    unsigned parsed=firmftp_config(io_buffer,n,&settings)?0:1;
    config=settings.wifi;
    wifi_secret_clear(io_buffer,sizeof(io_buffer));
    if(parsed) { stage_error("FAIL CONFIG",E_CONFIG+parsed); return false; }
    stage("EXPORT ROOT",0);
    if(!ftp_native_root_check(settings.ftp.root)) { stage_error("FAIL EXPORT ROOT",E_ROOT); return false; }
    clock_native_configure(settings.ftp.timezone_offset_minutes);
    config_read_ok=true;
    log_native_configure(settings.log_display_level,settings.log_file_level,settings.log_file,settings.log_scrollback_bytes,settings.log_file_max_bytes,settings.log_keep_files);
    log_export_root(settings.ftp.root);
    ee_printf("\x1b[6;1HSD config: PASS  Export root: PASS\n");
    return true;
}
static void show_radio(void)
{
    const RadioResult *r=&network.result;
    const WifiSessionResult *a=&preflight.result;
    ee_printf("\x1b[9;1HSDIO: %-25s\n",sdio_error_name(radio.error));
    ee_printf("ID: %04X:%04X Chip: %08lX\n",radio.vendor,radio.device,(unsigned long)radio.chip_id);
    ee_printf("Radio: %-27s\n",connection_attempted ? wifi_error_name(a->error):radio_error_name(r->error));
    ee_printf("Last: %-25s\n",connection_attempted ? wifi_stage_name(a->stage):radio_stage_name(r->stage));
    if(absent_ap_probe) ee_printf("Known AP seen: %u  Test matches: %u\n",a->bss_matches!=0,r->target_count);
    else ee_printf("Selected MHz: %u  WPA2/AES: %u\n",a->selected_frequency,a->security_compatible);
    ee_printf("HTC: %u WMI: %u  FW checked: %u/4\n",r->htc_ready,r->wmi_ready,r->verified_blobs);
    ee_printf("Assoc: %u  M4 TX: %lu  Keys: %lu\n",a->associated,
              (unsigned long)authentication.result.m4_submitted,(unsigned long)a->keys_submitted);
    ee_printf("Reset held: %u  FW I/O: %lu / %u\n",radio.quiesced,(unsigned long)firmware_io,failed_blob);
    if(connection_attempted) {
        if(a->error==WIFI_DATA_FORMAT) ee_printf("Frame check: %-23s\n",net_frame_check_name(a->frame.check));
        else ee_printf("WPA2: %-18s DHCP: %u\n",wifi_auth_error_name(authentication.result.error),net_ip_result()->lease_obtained);
    }
    else if(r->error==RADIO_CHANNEL_LIST)
        ee_printf("CH check: %-22s\n",radio_channel_check_name(r->channel.check));
    else ee_printf("HTC check: %-21s\n",radio_htc_check_name(r->htc.check));
    if(absent_ap_probe) ee_printf("\x1b[18;1HAbsent AP: no association expected\n");
    else if(bad_pmk_probe) ee_printf("\x1b[18;1HBad key: auth rejection expected\n");
    else ee_printf("\x1b[18;1HTCP: %-19s Check: %u\n",tcp_diag_error_name(tcp_diag_result()->error),tcp_diag_result()->stream.error);
    const NetIpResult *ip=net_ip_result();
    ee_printf("GTK updates: %lu  Replies: %lu\n",(unsigned long)authentication.result.group_keys_submitted,
              (unsigned long)authentication.result.group2_submitted);
    if(ip->lease_obtained) ee_printf("\x1b[4;1HLease: %u.%u.%u.%u (closed)    \n",ip->lease[0],ip->lease[1],ip->lease[2],ip->lease[3]);
}
static void diagnostics(void)
{
    if(!storage_before()) return;
    stage("FTP CONFIG / ROOT",0);
    if(!ftp_native_load(&settings.ftp,pump)) {stage_error("FAIL FTP CONFIG / ROOT",1);return;}
    bool ready;
    if(absent_ap_probe) {
        stage("ABSENT AP RAM TEST",0);
        ready=absent_substituted=wifi_absent_config(&absent_config,&config);
        credential_result.slot=UINT8_MAX; /* No auth input or nonce reservation. */
        if(!ready) { stage_error("FAIL AP TEST INPUT",E_AP_TEST); return; }
    } else {
        stage("AUTH / DEVICE ENTROPY",0);
        ready=!wifi_load_credentials_native(&config,settings.raw_pmk?NULL:settings.passphrase,
                                           settings.passphrase_size,settings.raw_pmk?settings.pmk:NULL,
                                           &material,&credential_result,pump);
    }
    firmftp_config_clear_key(&settings);
    wifi_secret_clear(&settings.ftp,sizeof(settings.ftp));
    if(ready) {
        log_native_flush(false);
        event_log(&runtime_log,LOG_INFO,"network","Starting Wi-Fi");
        stage("FW SD LOAD",0);
        firmware_io=radio_load_native(&firmware,&failed_blob);
        while(!firmware_io) {
            attempt_served=false;attempt_ready=0;attempt_started=elapsed_ticks/platform_ticks_per_ms();bootstrap_attempted=connection_attempted=false;
            pending_restart=(RecoveryStep){0};uint64_t previous=attempt_count;
            memset(&network.result,0,sizeof(network.result));memset(&preflight.result,0,sizeof(preflight.result));
            log_native_resume();
            (void)sdio_session_native(&radio,pump,radio_stage,radio_continue,NULL);
            log_native_pause();
            if(previous==attempt_count) (void)record_attempt();
            attempts[(attempt_count-1)%RECOVERY_RECORDS].radio=radio.error;
            attempts[(attempt_count-1)%RECOVERY_RECORDS].clean&=radio.quiesced;
            if(pump()||radio.error!=SDIO_OK||!radio.quiesced||pending_restart.action!=RECOVERY_RESTART) break;
            /* Timeout fallback only: SDIO has now safely reset its own radio. */
            if(!retry_wait(pending_restart)||!reload_settings()) break;
            attempt_kind=RECOVERY_RESTART;
        }
    }
    wifi_secret_clear(&material,sizeof(material)); wifi_auth_clear(&authentication);
    show_radio();
    /* Probe always quiesces its own controller before ARM9 storage is touched. */
    stage("SD ROOT STATUS",0);
    Result res=0;
    storage_ready=ftp_native_root_check(ftp_native_config()->root);
    ee_printf("\x1b[6;1HSD config: PASS  Export root: %-7s\n",storage_ready ? "PASS":"FAIL");
    if(!storage_ready) stage_error("FAIL SD ROOT STATUS",res ? res:E_ROOT);
    else if(recovery_error) stage_error("FAIL RECONNECT INPUT",recovery_error);
    else if(credential_result.error) {
        ee_printf("\x1b[17;1HAuth input: %-23s\n",wifi_credential_error_name(credential_result.error));
        stage_error("FAIL AUTH INPUT",credential_result.filesystem_error ?
              credential_result.filesystem_error:credential_result.error);
    }
    else if(firmware_io) stage_error("FAIL FW SD LOAD",firmware_io);
    else if(radio.error) stage_level(radio.error==SDIO_CANCELLED?"SERVICE STOPPED":"RADIO SAFE STOP",radio.error,radio.error==SDIO_CANCELLED?LOG_DEBUG:LOG_ERROR);
    else if(absent_ap_probe) {
        bool expected=absent_substituted && wifi_absent_rejected(&network.result,&preflight) &&
                      !connection_attempted && radio.quiesced && !credential_result.reserved &&
                      !net_ip_result()->started && !tcp_diag_result()->started;
        stage_level(expected ? "AP ABSENT CHECK PASSED":"AP ABSENT CHECK FAILED",
              network.result.error ? network.result.error:E_AP_TEST,expected?LOG_INFO:LOG_ERROR);
    }
    else if(network.result.error) stage_level(network.result.error==RADIO_CANCELLED?"SERVICE STOPPED":"RADIO SAFE STOP",network.result.error,network.result.error==RADIO_CANCELLED?LOG_DEBUG:LOG_ERROR);
    else if(bad_pmk_probe) {
        bool expected=wifi_bad_pmk_rejected(&preflight) && radio.quiesced &&
                      !net_ip_result()->started && !tcp_diag_result()->started;
        stage_level(expected ? "BAD KEY CHECK PASSED":"BAD KEY CHECK FAILED",preflight.result.error,expected?LOG_INFO:LOG_ERROR);
    } else stage_level(preflight.result.error==WIFI_CANCELLED ? "SERVICE STOPPED":preflight.result.error ? "NETWORK SAFE STOP":"TCP CHECK PASSED",preflight.result.error,preflight.result.error&&preflight.result.error!=WIFI_CANCELLED?LOG_ERROR:LOG_DEBUG);
}
/* Detailed telemetry is explicit (L+R) or best-effort on exit. It appends to
 * the same chronological log. Only a manual request bypasses the level filter. */
static bool append_log(const char *fmt,...) __attribute__((format(printf,1,2)));
static bool append_log(const char *fmt,...)
{
    va_list args;va_start(args,fmt);event_log_v(&runtime_log,LOG_DEBUG,"details",fmt,args);va_end(args);return true;
}
static void log_diagnostics(const char *reason,bool force)
{
    if(!event_log_diagnostics_begin(&runtime_log,force))return;
    const FtpResult *live=ftp_server_result();
    uint64_t uploads=total_uploads,transfers=total_transfers,written=total_written,synced=total_synced,acked=total_acked;
    if(live->running){uploads+=live->uploads;transfers+=live->transfers;written+=live->written;synced+=live->synced;acked+=live->acked;}
    event_log(&runtime_log,LOG_INFO,"FTP","%s totals: uploads %llu, transfers %llu; written %llu B, synced %llu B, download ACKed %llu B",
        reason,(unsigned long long)uploads,(unsigned long long)transfers,
        (unsigned long long)written,(unsigned long long)synced,(unsigned long long)acked);
    if(!event_log_enabled(&runtime_log,LOG_DEBUG)){event_log_diagnostics_end(&runtime_log);return;}
    event_log(&runtime_log,LOG_DEBUG,"diagnostics","BEGIN detailed diagnostics: %s",reason);
    bool ok=append_log("Diagnostic counters at this checkpoint\nbuild=%s\nmodel=%s\nnetwork=%s\nauthentication=SEE_COUNTERS\nip=SEE_COUNTERS\nftp_writes=SEE_COUNTERS\n"
        "firmware_profile=ar6014-nwm-11264\nconfig_read_ok=%u export_root_ok_after=%u\ninput_edges=%lu\n"
        "radio_error=%u %s stage=%u %s elapsed_ticks=%lu quiesced=%u\n"
        "controller_revision=%04x ports=%04x ocr=%08lx rca=%04x\n"
        "cccr=%02x sd_revision=%02x caps=%02x functions=%u io_enable=%02x io_ready=%02x irq_enable=%02x bus=%02x\n"
        "vendor=%04x device=%04x identity_valid=%u common_cis=%06lx f0_max_block=%u\n"
        "chip_id=%08lx chip_id_valid=%u\n"
        "commands=%lu cmd52_read_bytes=%lu cmd52_write_bytes=%lu pio_read_bytes=%lu pio_write_bytes=%lu data_commands_ok=%lu\n"
        "last_command=%04x arg=%08lx response=%08lx status=%08lx error_status=%08lx\n",
        FIRMFTP_BUILD_ID,model_name(),absent_ap_probe ? "AP_ABSENCE_TEST":(bad_pmk_probe ? "WPA2_BAD_PMK_TEST":(ftp_native_memory()?"WPA2_TCP_MEMORY":"WPA2_FTP")),config_read_ok,storage_ready,(unsigned long)input_count,
        radio.error,sdio_error_name(radio.error),radio.stage,sdio_stage_name(radio.stage),
        (unsigned long)radio.elapsed_ticks,radio.quiesced,radio.controller_revision,radio.controller_ports,
        (unsigned long)radio.ocr,radio.rca,radio.revision,radio.sd_revision,radio.capabilities,
        radio.num_functions,radio.io_enable,radio.io_ready,radio.irq_enable,radio.bus_interface,
        radio.vendor,radio.device,radio.identity_valid,(unsigned long)radio.common_cis,radio.function0_max_block,
        (unsigned long)radio.chip_id,radio.chip_id_valid,(unsigned long)radio.commands,
        (unsigned long)radio.direct_read_bytes,(unsigned long)radio.direct_write_bytes,
        (unsigned long)radio.pio_read_bytes,(unsigned long)radio.pio_write_bytes,(unsigned long)radio.data_commands_ok,
        radio.last_command,(unsigned long)radio.last_arg,(unsigned long)radio.last_response,
        (unsigned long)radio.last_status,(unsigned long)radio.last_error_status);
    if(ok) ok=append_log("sdio_cis_speed=%02x cis_max_hz=%lu data_clock_hz=%lu data_clock_reg=%04x data_clock_verified=%u bus_width=%u\n",
        radio.cis_speed,(unsigned long)radio.cis_max_hz,(unsigned long)radio.data_clock_hz,
        radio.data_clock_reg,radio.data_clock_verified,radio.data_bus_width);
    if(ok) ok=append_log("sdio_width_attempted=%u width_verified=%u bus_before=%02x bus_after=%02x caps_before=%02x caps_after=%02x host_option=%04x\n",
        radio.data_width_attempted,radio.data_width_verified,radio.width_bus_before,radio.width_bus_after,
        radio.width_caps_before,radio.width_caps_after,radio.data_option);
    if(ok) ok=append_log("cis_headers=%u last_address=%06lx id=%02x length=%02x id_valid=%u length_valid=%u\n"
        "cis_empty_tuples=%u first_empty_address=%06lx first_empty_id=%02x\n",
        radio.cis_tuple_count,(unsigned long)radio.cis_tuple_address,radio.cis_tuple_id,
        radio.cis_tuple_length,radio.cis_tuple_id_valid,radio.cis_tuple_length_valid,
        radio.cis_empty_tuples,(unsigned long)radio.cis_first_empty_address,radio.cis_first_empty_id);
    for(unsigned i=0;ok && i<radio.num_functions && i<7;++i) {
        const SdioFunction *f=&radio.functions[i];
        ok=append_log("function=%u interface=%02x extended=%02x cis=%06lx block_size=%u\n",
            i+1,f->interface_code,f->extended_interface,(unsigned long)f->cis,f->block_size);
    }
    const RadioResult *r=&network.result;
    if(ok) ok=append_log("bootstrap_attempted=%u firmware_io=%lu failed_blob=%u ssid_configured=%u\n"
        "bootstrap_error=%u %s stage=%u %s elapsed_ticks=%lu ticks_per_ms=%lu\n"
        "verified_blobs=%u expanded_bytes=%lu uploaded_payload_bytes=%lu\n"
        "bmi_version=%08lx type=%lu commands=%lu last_cmd=%lu helper_result=%08lx\n"
        "board_before=%lu board_after=%lu board_pointer=%08lx\n"
        "htc_ready=%u wmi_ready=%u wmi_version=%08lx version12=%u version14=%u phy=%u\n"
        "credit_total=%u available=%u size=%u returned=%lu control_ep=%u max_eps=%u\n"
        "rx_packets=%lu tx_packets=%lu unknown_events=%lu last_event=%04x length=%u\n"
        "host_status=%02x cpu_status=%02x error_status=%02x count_status=%02x lookahead_valid=%02x\n"
        "scan_done=%u status=%lu channels=%u ap_count=%u target_count=%u bss_events=%u overflow=%u\n",
        bootstrap_attempted,(unsigned long)firmware_io,failed_blob,config.ssid_length!=0,
        r->error,radio_error_name(r->error),r->stage,radio_stage_name(r->stage),(unsigned long)r->elapsed_ticks,
        (unsigned long)platform_ticks_per_ms(),r->verified_blobs,(unsigned long)r->expanded_bytes,(unsigned long)r->upload_bytes,
        (unsigned long)r->bmi_version,(unsigned long)r->bmi_type,(unsigned long)r->bmi_commands,
        (unsigned long)r->bmi_last_command,(unsigned long)r->helper_result,
        (unsigned long)r->board_before,(unsigned long)r->board_after,(unsigned long)r->board_pointer,
        r->htc_ready,r->wmi_ready,(unsigned long)r->wmi_version,r->wmi_version12,r->wmi_version14,r->phy,
        r->credit_total,r->credit_available,r->credit_size,(unsigned long)r->credit_returned,r->control_endpoint,r->max_endpoints,
        (unsigned long)r->rx_packets,(unsigned long)r->tx_packets,(unsigned long)r->unknown_events,r->last_event,r->last_event_size,
        r->host_status,r->cpu_status,r->error_status,r->count_status,r->lookahead_valid,
        r->scan_done,(unsigned long)r->scan_status,r->channel_count,r->ap_count,r->target_count,r->bss_events,r->ap_overflow);
    if(ok) ok=append_log("htc_check=%u %s lookahead=%08lx header_valid=%u header=%08lx control0=%02x control1=%02x\n"
        "htc_payload_bytes=%u control_valid=%u control_id=%04x ready_valid=%u ready_credits=%u ready_credit_size=%u ready_endpoints=%u\n",
        r->htc.check,radio_htc_check_name(r->htc.check),(unsigned long)r->htc.lookahead,
        r->htc.header_valid,(unsigned long)r->htc.header,r->htc.control[0],r->htc.control[1],
        r->htc.payload_bytes,r->htc.control_valid,r->htc.control_id,r->htc.ready_valid,
        r->htc.ready_credits,r->htc.ready_credit_size,r->htc.ready_endpoints);
    if(ok) ok=append_log("htc_service_valid=%u service_id=%04x status=%u endpoint=%u maximum=%u\n",
        r->htc.service_valid,r->htc.service_id,r->htc.service_status,
        r->htc.service_endpoint,r->htc.service_max_message);
    if(ok) ok=append_log("channel_check=%u %s header_valid=%u byte0=%02x count=%u payload_bytes=%u expected_bytes=%u\n"
        "channel_entry_valid=%u index=%u frequency=%u\n",
        r->channel.check,radio_channel_check_name(r->channel.check),r->channel.header_valid,
        r->channel.reserved,r->channel.count,r->channel.payload_bytes,r->channel.expected_bytes,
        r->channel.entry_valid,r->channel.entry_index,r->channel.frequency);
    if(ok) ok=append_log("wmi_command_error_valid=%u command=%04x code=%u\n",
        r->wmi_command_error_valid,r->wmi_command_error_id,r->wmi_command_error_code);
    for(unsigned i=0;ok && i<r->verified_blobs && i<4;++i) {
        const RadioBlobSpec *b=&radio_profile()->blobs[i]; char hash[65];
        for(unsigned j=0;j<32;++j) snprintf(hash+2*j,3,"%02x",b->sha256[j]);
        ok=append_log("firmware=%s bytes=%lu sha256=%s\n",b->name,(unsigned long)b->size,hash);
    }
    for(unsigned i=1;ok && i<RADIO_ENDPOINTS;++i) if(r->endpoints[i].service)
        ok=append_log("endpoint=%u service=%04x maximum=%u debt=%u\n",i,r->endpoints[i].service,
            r->endpoints[i].max_message,r->endpoints[i].debt);
    for(unsigned i=0;ok && i<r->channel_count && i<RADIO_CHANNELS;++i)
        ok=append_log("channel_index=%u mhz=%u\n",i,r->channels[i]);
    for(unsigned i=0;ok && i<r->ap_count;++i)
        ok=append_log("ap_index=%u mhz=%u rssi=%d privacy_rsn_bits=%u target_match=%u\n",i,
            r->aps[i].frequency,r->aps[i].rssi,r->aps[i].security,r->aps[i].target_match);
    const WifiSessionResult *a=&preflight.result;
    if(ok) ok=append_log("bad_pmk_test=%u ram_key_substituted=%u expected_auth_rejection=%u\n",
        bad_pmk_probe,a->bad_pmk_substituted,wifi_bad_pmk_rejected(&preflight));
    if(ok) ok=append_log("absent_ap_test=%u ram_ssid_substituted=%u known_ap_matches=%lu expected_ap_absence=%u auth_input_skipped=%u\n",
        absent_ap_probe,absent_substituted,(unsigned long)a->bss_matches,
        absent_substituted && wifi_absent_rejected(&network.result,&preflight),absent_ap_probe);
    if(ok) ok=append_log("connection_attempted=%u error=%u %s stage=%u %s elapsed_ticks=%lu\n"
        "wifi_profile=nwm-host-auth1-cipher4-match8-passive\n"
        "mac_seen=%u profile_known=%u selected=%u mhz=%u rssi=%d rsn_caps=%04x compatible=%u\n"
        "bss_matches=%lu eligible_events=%lu malformed_rsn=%lu unsupported_security=%lu\n"
        "associated=%u eapol_m1=%u disconnect_submitted=%u control_frames=%lu data_frames=%lu ignored_data=%lu eapol_frames=%lu\n"
        "wifi_last_command=%04x bytes=%u last_event=%04x bytes=%u transport_error=%u\n"
        "command_error_valid=%u id=%04x code=%u disconnect_valid=%u reason=%u status=%u bytes=%u\n"
        "disconnect_full=%u declared_assoc_bytes=%u available_tail_bytes=%u\n"
        "assoc_bytes=%u beacon_ie_bytes=%u request_bytes=%u response_bytes=%u\n"
        "data_ep=%u info=%02x bytes=%u ethertype=%04x eapol_version=%u descriptor=%u key_info=%04x key_length=%u key_data_bytes=%u\n",
        connection_attempted,a->error,wifi_error_name(a->error),a->stage,wifi_stage_name(a->stage),(unsigned long)a->elapsed_ticks,
        a->mac_seen,a->profile_known,a->selected,a->selected_frequency,a->selected_rssi,a->rsn_capabilities,a->security_compatible,
        (unsigned long)a->bss_matches,(unsigned long)a->eligible_events,(unsigned long)a->malformed_rsn,(unsigned long)a->unsupported_security,
        a->associated,a->eapol_m1,a->disconnect_submitted,(unsigned long)a->control_frames,(unsigned long)a->data_frames,
        (unsigned long)a->ignored_data,(unsigned long)a->eapol_frames,
        a->last_command,a->last_command_bytes,a->last_event,a->last_event_bytes,a->transport_error,
        a->command_error_valid,a->command_error_id,a->command_error_code,
        a->disconnect_valid,a->disconnect_reason,a->disconnect_status,a->disconnect_bytes,
        a->disconnect_full,a->disconnect_assoc_bytes,a->disconnect_tail_bytes,
        a->assoc_bytes,a->beacon_ie_bytes,a->assoc_request_bytes,a->assoc_response_bytes,
        a->data_endpoint,a->data_info,a->data_bytes,a->ethertype,a->eapol_version,a->descriptor,a->key_info,a->key_length,a->key_data_bytes);
    if(ok) ok=append_log("data_check=%u %s length_present=%u declared=%u available=%u llc_snap=%u snap_valid=%u snap_type=%04x padding=%u\n"
        "padded_frames=%lu padding_bytes=%lu padded_arp_frames=%lu padded_ip_frames=%lu\n",
        a->frame.check,net_frame_check_name(a->frame.check),a->frame.length_present,a->frame.declared,
        a->frame.available,a->frame.llc_snap,a->frame.snap_valid,a->frame.ethertype,a->frame.padding,
        (unsigned long)a->padded_frames,(unsigned long)a->padding_bytes,
        (unsigned long)a->padded_arp_frames,(unsigned long)a->padded_ip_frames);
    if(ok) ok=append_log("unsupported_llc=%lu unsupported_oui=%lu ignored_check=%u ignored_declared=%u ignored_available=%u ignored_llc_snap=%u ignored_padding=%u\n",
        (unsigned long)a->unsupported_llc,(unsigned long)a->unsupported_oui,
        a->ignored_frame.check,a->ignored_frame.declared,a->ignored_frame.available,
        a->ignored_frame.llc_snap,a->ignored_frame.padding);
    if(ok) ok=append_log("rx_polls=%lu rx_poll_ticks=%lu rx_poll_max_ticks=%lu rx_poll_timeouts=%lu\n",
        (unsigned long)a->rx_polls,(unsigned long)a->rx_poll_ticks,
        (unsigned long)a->rx_poll_max_ticks,(unsigned long)a->rx_poll_timeouts);
    if(ok) ok=append_log("device_nonce=%u entropy_error=%u %s entropy_words=%lu entropy_ticks=%lu plaintext_config=%u\n",
        credential_result.device_nonce,credential_result.entropy.error,wifi_entropy_error_name(credential_result.entropy.error),
        (unsigned long)credential_result.entropy.words,(unsigned long)credential_result.entropy.elapsed_ticks,
        config.plaintext_credentials);
    const WifiAuthResult *auth=&authentication.result;
    if(ok) ok=append_log("credential_error=%u %s filesystem_error=%lu nonce_reserved=%u nonce_slot=%u passphrase_derived=%u\n"
        "supplicant=hostap-9c6ac75f731c state=%d error=%u %s completed=%u ignored_eapol=%lu\n"
        "auth_heap_used=%lu auth_heap_high=%lu queued_keys=%lu queued_tx=%lu m2_submitted=%lu\n"
        "eapol_tx_frames=%lu eapol_tx_body_bytes=%lu group_key_submitted=%lu group_reply_submitted=%lu\n"
        "group_updates=%lu last_ticks=%lu max_ticks=%lu\n",
        credential_result.error,wifi_credential_error_name(credential_result.error),(unsigned long)credential_result.filesystem_error,
        credential_result.reserved,credential_result.slot,credential_result.passphrase_derived,
        authentication.state,auth->error,wifi_auth_error_name(auth->error),authentication.completed,(unsigned long)authentication.dropped,
        (unsigned long)ff_wpa_heap_used(),(unsigned long)ff_wpa_heap_high(),(unsigned long)authentication.queued_keys,
        (unsigned long)authentication.queued_tx,(unsigned long)auth->m2_submitted,
        (unsigned long)a->data_tx_frames,(unsigned long)a->data_tx_bytes,
        (unsigned long)auth->group_keys_submitted,(unsigned long)auth->group2_submitted,
        (unsigned long)a->group_updates,(unsigned long)a->group_last_ticks,(unsigned long)a->group_max_ticks);
    const NetIpResult *ip=net_ip_result();
    if(ok) ok=append_log("keys_ready=%u key_mask=%u m4_submitted=%lu keys_submitted=%lu sync_submitted=%lu\n"
        "ip_started=%u dhcp_lease=%u dhcp_state=%u dhcp_before_stop=%u dhcp_states_seen=%04x ip_stopped=%u address_cleared=%u\n"
        "ip_rx_frames=%lu rx_bytes=%lu rx_dropped=%lu tx_queued=%lu tx_submitted=%lu tx_bytes=%lu tx_discarded=%lu tx_full=%lu tx_depth=%u tx_high=%u\n"
        "arp_received=%lu icmp_received=%lu udp_received=%lu mem_used=%lu mem_high=%lu pbuf_used=%lu pbuf_high=%lu udp_used=%lu timeouts_used=%lu\n",
        auth->keys_ready,auth->key_mask,
        (unsigned long)auth->m4_submitted,(unsigned long)a->keys_submitted,(unsigned long)a->sync_submitted,
        ip->started,ip->lease_obtained,ip->dhcp_state,ip->dhcp_state_before_stop,ip->dhcp_states_seen,ip->stopped,ip->address_cleared,
        (unsigned long)ip->rx_frames,(unsigned long)ip->rx_bytes,(unsigned long)ip->rx_dropped,
        (unsigned long)ip->tx_queued,(unsigned long)ip->tx_submitted,(unsigned long)ip->tx_bytes,
        (unsigned long)ip->tx_discarded,(unsigned long)ip->tx_full,ip->tx_depth,ip->tx_high,
        (unsigned long)ip->arp_received,(unsigned long)ip->icmp_received,(unsigned long)ip->udp_received,
        (unsigned long)ip->mem_used,(unsigned long)ip->mem_high,(unsigned long)ip->pbuf_used,
        (unsigned long)ip->pbuf_high,(unsigned long)ip->udp_used,(unsigned long)ip->timeouts_used);
    const FtpResult *ftp=ftp_server_result();
    if(ok) ok=append_log("ftp_sessions=%lu logins=%lu login_failures=%lu commands=%lu malformed=%lu transfers=%lu aborts=%lu fs_errors=%lu stopped=%u\n"
        "ftp_read=%llu queued=%llu acked=%llu max_fs_ms=%lu skipped_entries=%lu\n",
        (unsigned long)ftp->sessions,(unsigned long)ftp->logins,(unsigned long)ftp->login_failures,(unsigned long)ftp->commands,
        (unsigned long)ftp->malformed,(unsigned long)ftp->transfers,(unsigned long)ftp->aborts,(unsigned long)ftp->fs_errors,ftp->stopped,
        (unsigned long long)ftp->file_read,(unsigned long long)ftp->queued,(unsigned long long)ftp->acked,
        (unsigned long)ftp->max_fs_ms,(unsigned long)ftp->skipped_entries);
    if(ok) ok=append_log("ftp_resume_prefix_copied=%llu\n",(unsigned long long)ftp->prefix_copied);
    if(ok) ok=append_log("ftp_writes_configured=%u unlocked=%u uploads=%lu received=%llu written=%llu synced=%llu retained_temps=%lu\n",
        ftp_native_config()->writes,ftp_native_config()->unlocked,(unsigned long)ftp->uploads,
        (unsigned long long)ftp->received,(unsigned long long)ftp->written,
        (unsigned long long)ftp->synced,(unsigned long)ftp->retained_temps);
    if(ok) ok=append_log("attempts=%llu recent=%u rescans=%llu restarts=%llu input_error=%lu\n",(unsigned long long)attempt_count,attempt_kept,(unsigned long long)recovery.retries,(unsigned long long)recovery.restarts,(unsigned long)recovery_error);
    if(ok) ok=append_log("attempt_resource_highwater_scope=boot; ring/fs=attempt recovery_data_discarded=%lu\n",(unsigned long)network.recovery_discarded);
    for(unsigned i=0;ok&&i<attempt_kept;++i) {
        const Attempt *a=recent_attempt(i);
        unsigned long long id=(unsigned long long)(attempt_count-attempt_kept+i);
        ok=append_log("attempt_timing=%llu kind=%u started_ms=%llu ended_ms=%llu ready_ms=%llu wait_ms=%lu elapsed_ms=%llu\n",
            id,a->kind,(unsigned long long)a->started,(unsigned long long)a->ended,(unsigned long long)a->ready,
            (unsigned long)a->wait_ms,(unsigned long long)(a->ended-a->started));
        if(ok) ok=append_log("attempt=%llu radio=%u boot=%u session=%u served=%u clean=%u uploads=%lu written=%llu acked=%llu io_errors=%lu retained_temps=%lu\n",
            id,a->radio,a->boot,a->session,a->served,a->clean,(unsigned long)a->ftp.uploads,
            (unsigned long long)a->ftp.written,(unsigned long long)a->ftp.acked,
            (unsigned long)a->ftp.io_errors,(unsigned long)a->ftp.retained_temps);
        if(ok) ok=append_log("attempt_resources=%llu mem_high=%lu pbuf_high=%lu tcp_high=%lu segments_high=%lu auth_high=%lu rx_ring_high=%lu fs_max_ms=%lu\n",
            id,(unsigned long)a->mem_high,(unsigned long)a->pbuf_high,(unsigned long)a->tcp_high,
            (unsigned long)a->segments_high,(unsigned long)a->auth_high,(unsigned long)a->ftp.rx_buffer_high,(unsigned long)a->ftp.max_fs_ms);
    }
    if(ok) ok=append_log("ftp_rx_buffer_high=%lu rx_refused=%lu rx_retries=%lu write_jobs=%lu write_ms=%llu\n",
        (unsigned long)ftp->rx_buffer_high,(unsigned long)ftp->rx_refused,(unsigned long)ftp->rx_retries,
        (unsigned long)ftp->write_jobs,(unsigned long long)ftp->write_ms);
    const TcpDiagResult *tcp=tcp_diag_result();
    if(ok) ok=append_log("tcp_started=%u accepted=%u error=%u %s peer_fin=%u closing=%u done=%u stopped=%u secret_cleared=%u elapsed_ms=%lu\n"
        "stream_error=%u %s blocks=%lu bytes=%lu elapsed_ms=%lu minimum_ms=%lu done=%u\n"
        "tcp_received=%lu consumed=%lu queued=%lu acked=%lu refused=%lu busy=%lu pending=%u pending_high=%u\n"
        "tcp_rx_segments=%lu pcbs_used=%lu pcbs_high=%lu listeners=%lu segments_used=%lu segments_high=%lu\n",
        tcp->started,tcp->accepted,tcp->error,tcp_diag_error_name(tcp->error),tcp->peer_fin,tcp->closing,tcp->done,
        tcp->stopped,tcp->secret_cleared,(unsigned long)tcp->elapsed_ms,
        tcp->stream.error,test_stream_error_name(tcp->stream.error),(unsigned long)tcp->stream.blocks,
        (unsigned long)tcp->stream.bytes,(unsigned long)tcp->stream.elapsed_ms,(unsigned long)tcp->stream.minimum_ms,tcp->stream.done,
        (unsigned long)tcp->received,(unsigned long)tcp->consumed,(unsigned long)tcp->queued,(unsigned long)tcp->acked,
        (unsigned long)tcp->refused,(unsigned long)tcp->busy,tcp->pending,tcp->pending_high,
        (unsigned long)ip->tcp_received,(unsigned long)ip->tcp_used,(unsigned long)ip->tcp_high,
        (unsigned long)ip->tcp_listen_used,(unsigned long)ip->tcp_seg_used,(unsigned long)ip->tcp_seg_high);
    char hash[65];for(unsigned i=0;i<32;++i)snprintf(hash+2*i,3,"%02x",tcp->stream.digest[i]);
    if(ok)ok=append_log("stream_sha256=%s",hash);
    if(!ok) event_log(&runtime_log,LOG_WARN,"diagnostics","Some diagnostic fields could not be formatted");
    event_log(&runtime_log,LOG_DEBUG,"diagnostics","END detailed diagnostics: %s",reason);
    event_log_diagnostics_end(&runtime_log);
}
static void log_ftp_events(void)
{
    static uint64_t dropped;
    /* Bounded dequeue in application context, never from raw TCP callbacks.
     * Queue overflow is visible; diagnostic logging cannot grow the queue. */
    FtpEvent e;
    for(unsigned i=0;i<8&&ftp_event_pop(&e);++i) service_log_ftp(&runtime_log,&e);
    uint64_t lost=ftp_event_dropped();
    if(lost!=dropped) event_log(&runtime_log,LOG_WARN,"logging","FTP event queue full; %llu event(s) omitted",(unsigned long long)(lost-dropped));
    dropped=lost;
}

int main(void)
{
    platform_stage="DISPLAY INIT";
    GFX_init(GFX_BGR565,GFX_BGR565,GFX_TOP_2D); consoleInit(GFX_LCD_BOT,NULL);
    platform_console_ready=true;
    ftp_native_workspace_init();log_native_init(pump);
    event_log(&runtime_log,LOG_INFO,"boot","firmftp %s; console %s",FIRMFTP_BUILD_ID,model_name());
    boot_ticks=last_ticks=refresh=platform_ticks(); previous_keys=REG_HID_PAD;
    ee_printf("firmftp - %s\n%s\nModel: %s (MCU %u)\n"
        "%s\nFTP: OFF  Writes: OFF  Root: pending config\n",absent_ap_probe ? "absent AP test":(bad_pmk_probe ? "bad key test":"FTP"),FIRMFTP_BUILD_ID,
        model_name(),(unsigned)MCU_getSystemModel(),absent_ap_probe ? "Passive scan / IP disabled":(bad_pmk_probe ? "WPA2 rejection test / IP disabled":"WPA2 / DHCP / TCP  IP: --"));
    ee_printf("\x1b[21;1HL+R: diagnostics (5s cooldown)\nSTART: power off  B: stop service\n");
    stage("DISPLAY OK",0); diagnostics();
    wifi_secret_clear(io_buffer,sizeof(io_buffer));
    wifi_secret_clear(&settings,sizeof(settings));
    ftp_native_clear_credentials();
    log_native_flush(false);log_native_resume();
    ee_printf("\x1b[23;1HLog on top; START: safe shutdown\n");
    while(!exit_requested) {(void)pump();platform_delay_ms(5);}
    log_native_pause();
    for(unsigned i=0;i<FTP_EVENT_CAPACITY/8;++i)log_ftp_events();
    log_diagnostics("exit",false);
    event_log(&runtime_log,LOG_INFO,"shutdown","Shutting down");
    log_native_flush(true);
    stage("UNMOUNT",0);
    if(mounted) { Result res=fUnmount(FS_DRIVE_SDMC); if(res) platform_fault("SD_UNMOUNT"); }
    stage("POWER OFF",0); cleanDCache();
    if(!I2C_writeRegIntSafe(I2C_DEV_CTR_MCU,MCU_REG_SYS_PWR,BIT(0))) platform_fault("MCU_POWER_OFF");
    platform_delay_ms(2000); platform_fault("POWER_OFF_TIMEOUT");
}
