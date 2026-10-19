/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include "event_log.h"
#include "ftp.h"
#include "recovery.h"

void service_log_ftp(EventLog *log, const FtpEvent *event_record);
void service_log_attempt(EventLog *log,
                         SdioError radio,
                         RadioError boot,
                         WifiSessionError session,
                         RadioError transport,
                         bool clean,
                         bool served,
                         bool diagnostic);
