/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "update.h"
// Separate fixed IDs, never renumber the donor protocol.
#define IPC_CMD9_UPDATE_PATH 0x4510u
#define IPC_CMD9_UPDATE_INSTALL 0x4690u
#define IPC_CMD9_UPDATE_FALLBACK 0x4790u
#define UPDATE_PATH_FALLBACK 0x4657424bu
#define UPDATE_FALLBACK_PATH "sdmc:/luma/payloads/firmftp.firm"
// Validate the loader destination without writing. Missing/invalid paths offer
// the fixed fallback; other storage failures remain errors.
uint32_t update_target_native(char output[UPDATE_PATH_MAX]);
// ARM9 captures this before runtime/TCM initialization. Never
// caller-controlled.
extern char firmftp_loader_path[UPDATE_PATH_MAX];
uint32_t update_install_native(const void *image,
                               size_t size,
                               const UpdateManifest *manifest,
                               bool fallback);
// ARM11 serializes with the settings owner. Input survives through completion.
bool update_submit_native(const void *image,
                          size_t size,
                          const UpdateManifest *manifest,
                          bool fallback);
bool update_path_submit_native(void);
const char *update_path_native(void);
void update_poll_native(void);
bool update_busy_native(void);
bool update_result_native(uint32_t *result);
