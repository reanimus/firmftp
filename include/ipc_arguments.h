/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include "ipc_handler.h"
#include <stdint.h>

// PXI arguments are 32-bit words, independent of the host's pointer width:
// send descriptors, receive descriptors, then scalar parameters. Each
// descriptor is an address followed by a byte count. Command encodings remain
// the source of truth for counts; do not overlay native pointer structs on this
// wire format.
#define FIRMFTP_IPC_WORDS(command)                                            \
  (2u * (IPC_CMD_SEND_BUFS_MASK(command) + IPC_CMD_RECV_BUFS_MASK(command)) + \
   IPC_CMD_PARAMS_MASK(command))

// These are layout helpers, not validators. The receiver must validate the
// complete command and all ranges before dereferencing pointers or touching
// caches. Senders supply a sufficiently sized word array and valid indices.
// PXI copies argument words at submission; pointed-to buffers remain owned by
// the transaction until completion. Helpers do no cache work or allocation.
static inline uint32_t ipc_buffer_address(const uint32_t *arguments,
                                          unsigned buffer) {
  return arguments[2u * buffer];
}

static inline void *ipc_buffer_pointer(const uint32_t *arguments,
                                       unsigned buffer) {
  return (void *)(uintptr_t)ipc_buffer_address(arguments, buffer);
}

static inline uint32_t ipc_buffer_size(const uint32_t *arguments,
                                       unsigned buffer) {
  return arguments[2u * buffer + 1u];
}

static inline unsigned ipc_parameter_start(uint32_t command) {
  return 2u *
         (IPC_CMD_SEND_BUFS_MASK(command) + IPC_CMD_RECV_BUFS_MASK(command));
}

static inline uint32_t ipc_parameter(const uint32_t *arguments,
                                     uint32_t command,
                                     unsigned parameter) {
  return arguments[ipc_parameter_start(command) + parameter];
}

static inline void ipc_set_buffer(uint32_t *arguments,
                                  unsigned buffer,
                                  const void *pointer,
                                  uint32_t bytes) {
  arguments[2u * buffer] = (uint32_t)(uintptr_t)pointer;
  arguments[2u * buffer + 1u] = bytes;
}

static inline void ipc_set_parameter(uint32_t *arguments,
                                     uint32_t command,
                                     unsigned parameter,
                                     uint32_t value) {
  arguments[ipc_parameter_start(command) + parameter] = value;
}
