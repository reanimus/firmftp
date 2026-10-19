/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "event_log.h"
#include "ftp.h"
#include "recovery.h"
void service_log_ftp(EventLog *,const FtpEvent *);
void service_log_attempt(EventLog *,SdioError,RadioError,WifiSessionError,RadioError,bool clean,bool served,bool diagnostic);
