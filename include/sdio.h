/* SPDX-License-Identifier: GPL-3.0-only */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// SDIO identification is one synchronous, bounded probe on ARM11's application
// context. All callbacks and result storage outlive the call. No ISR,
// allocation or DMA. service() runs between commands and during setup delays.
// It returns true for local cancellation. Register offsets refer only to the
// radio TMIO controller. See docs/SDIO.md for provenance, write inventory and
// timing hypotheses.
typedef enum {
  SDIO_OK,
  SDIO_BAD_INTERFACE,
  SDIO_UNSUPPORTED_MODEL,  // Legacy result value; preserve diagnostic
                           // numbering.
  SDIO_NO_CONTROLLER,
  SDIO_CANCELLED,
  SDIO_PROBE_TIMEOUT,
  SDIO_BUSY_TIMEOUT,
  SDIO_RESPONSE_TIMEOUT,
  SDIO_CONTROLLER_ERROR,
  SDIO_CARD_ERROR,
  SDIO_OCR_TIMEOUT,
  SDIO_BAD_OCR,
  SDIO_BAD_RCA,
  SDIO_NOT_RESET,
  SDIO_CIS_RANGE,
  SDIO_CIS_FORMAT,
  SDIO_CIS_LIMIT,
  SDIO_NO_MANFID,
  SDIO_UNSUPPORTED_CARD,
  SDIO_FUNCTION_TIMEOUT,
  SDIO_FIFO_TIMEOUT,
  SDIO_DATA_TIMEOUT,
  SDIO_BAD_CHIP_ID,
  SDIO_BAD_ARGUMENT,
  SDIO_CLOCK_UNSUPPORTED,
  SDIO_CLOCK_VERIFY,
  SDIO_WIDTH_UNSUPPORTED,
  SDIO_WIDTH_VERIFY
} SdioError;

typedef enum {
  SDIO_STAGE_HOST,
  SDIO_STAGE_RESET,
  SDIO_STAGE_IDLE,
  SDIO_STAGE_OCR,
  SDIO_STAGE_RCA,
  SDIO_STAGE_SELECT,
  SDIO_STAGE_CCCR,
  SDIO_STAGE_CIS,
  SDIO_STAGE_FBR,
  SDIO_STAGE_FUNCTION,
  SDIO_STAGE_CHIP,
  SDIO_STAGE_DONE,
  SDIO_STAGE_DATA_CLOCK,
  SDIO_STAGE_DATA_WIDTH
} SdioStage;

typedef struct {
  void *ctx;
  uint16_t (*read16)(void *, uint16_t);
  uint32_t (*read32)(void *, uint16_t);
  void (*write16)(void *, uint16_t, uint16_t);
  uint32_t (*ticks)(void *);
  bool (*service)(void *);
  void (*stage)(void *, SdioStage);
  void (*reset)(void *, bool asserted);
  void (*select_atheros)(void *);
  uint32_t ticks_per_ms;
} SdioIo;

typedef struct {
  uint32_t cis;
  uint16_t block_size;
  uint8_t interface_code;
  uint8_t extended_interface;
} SdioFunction;

typedef struct {
  SdioError error;
  SdioStage stage;
  uint32_t elapsed_ticks;
  uint32_t ocr;
  uint32_t chip_id;
  uint32_t last_arg;
  uint32_t last_response;
  uint32_t last_status;
  uint32_t last_error_status;
  uint32_t commands;
  uint32_t direct_read_bytes;
  uint32_t direct_write_bytes;
  uint32_t pio_read_bytes;
  uint32_t pio_write_bytes;
  uint32_t data_commands_ok;
  uint16_t controller_revision;
  uint16_t controller_ports;
  uint16_t rca;
  uint16_t vendor;
  uint16_t device;
  uint16_t function0_max_block;
  uint8_t cis_speed;
  uint32_t cis_max_hz;
  uint32_t data_clock_hz;
  uint16_t data_clock_reg;
  bool data_clock_verified;
  uint8_t width_bus_before;
  uint8_t width_bus_after;
  uint8_t width_caps_before;
  uint8_t width_caps_after;
  uint8_t data_bus_width;
  uint16_t data_option;
  bool data_width_attempted;
  bool data_width_verified;
  uint8_t revision;
  uint8_t sd_revision;
  uint8_t capabilities;
  uint8_t num_functions;
  uint8_t io_enable;
  uint8_t io_ready;
  uint8_t irq_enable;
  uint8_t bus_interface;
  uint16_t last_command;
  uint32_t common_cis;
  // Bounded parser evidence: last header and first empty entry, no strings.
  uint32_t cis_tuple_address;
  uint32_t cis_first_empty_address;
  uint16_t cis_tuple_count;
  uint16_t cis_empty_tuples;
  uint8_t cis_tuple_id;
  uint8_t cis_tuple_length;
  uint8_t cis_first_empty_id;
  bool cis_tuple_id_valid;
  bool cis_tuple_length_valid;
  bool identity_valid;
  bool chip_id_valid;
  bool quiesced;
  SdioFunction functions[7];
} SdioResult;

#define SDIO_COMMAND_MS 250u
#define SDIO_PROBE_MS 8000u
#define SDIO_SERVICE_MAX_MS 3600000u
#define SDIO_CIS_BYTES 1024u
#define SDIO_CIS_TUPLES 64u
// Borrowed only inside continuation, after identification and before safe stop.
// One ARM11 application owner; no ISR/DMA/allocations. Byte-mode transfers are
// 1..512 bytes; callers must retain buffers until return. Every transfer uses
// the proven command deadline; bootstrap has a 60 s total bound. A one-shot
// begin_service transition can extend only the identified continuation.
typedef struct {
  void *ctx;
  SdioError (*transfer)(
      void *, bool write, uint32_t address, uint8_t *, size_t);
  SdioError (*direct)(void *, bool write, uint32_t address, uint8_t *);
  uint32_t (*ticks)(void *);
  bool (*cancel)(void *);
  uint32_t ticks_per_ms;
  // One-shot after successful identification/bootstrap. Cannot pet a deadline;
  // 0 means persistent service; nonzero is a finite diagnostic deadline.
  // The 250 ms command and 8 s identification limits remain unchanged.
  bool (*begin_service)(void *, uint32_t milliseconds);
  // One-shot fixed /16 clock, known AR6014 only, CIS-limited. Caller waits for
  // validated firmware/scan readiness. Failure is terminal for this session.
  SdioError (*data_clock)(void *);
  // Fixed four-bit switch after verified data clock. On error reset/stop,
  // never submit data with mismatched host/card widths.
  SdioError (*data_width)(void *);
} SdioLink;

typedef void (*SdioContinuation)(const SdioLink *, const SdioResult *, void *);

/**
 * Identify the allowlisted radio, lend its link to `run`, then quiesce it.
 * The continuation executes synchronously and may not retain the borrowed link.
 * `host_io`, `probe_result` and `ctx` outlive the call. Error/stage evidence is
 * retained in the result even when cancellation or a bounded wait stops
 * probing.
 */
SdioError sdio_session(const SdioIo *host_io,
                       SdioResult *probe_result,
                       SdioContinuation run,
                       void *ctx);
SdioError sdio_probe(const SdioIo *host_io, SdioResult *probe_result);
const char *sdio_error_name(SdioError e);
const char *sdio_stage_name(SdioStage s);

// Checked wire construction; never masks invalid caller input into validity.
bool sdio_cmd52_arg(bool write,
                    unsigned function,
                    uint32_t address,
                    uint8_t value,
                    uint32_t *argument);
bool sdio_cmd53_arg(bool write,
                    unsigned function,
                    uint32_t address,
                    bool increment,
                    size_t bytes,
                    uint32_t *argument);

// Native wrapper binds the retail 3DS radio controller without an MCU-model
// whitelist. Enumeration and bootstrap validate controller/card/chip identity.
SdioError sdio_probe_native(SdioResult *result,
                            bool (*pump)(void),
                            void (*notify)(SdioStage));
SdioError sdio_session_native(SdioResult *result,
                              bool (*pump)(void),
                              void (*notify)(SdioStage),
                              SdioContinuation run,
                              void *task);
