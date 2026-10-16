/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* M1 is one synchronous, bounded probe on ARM11's application context. All
 * callbacks and result storage outlive the call. No ISR, allocation or DMA.
 * service() keeps UI/time alive and returns true for local cancellation.
 * Register offsets refer ONLY to the dedicated radio TMIO controller.
 * See docs/M1-SDIO.md for provenance, write inventory and timing hypotheses. */
typedef enum {
    M1_OK, M1_BAD_INTERFACE, M1_UNSUPPORTED_MODEL, M1_NO_CONTROLLER,
    M1_CANCELLED, M1_PROBE_TIMEOUT, M1_BUSY_TIMEOUT, M1_RESPONSE_TIMEOUT,
    M1_CONTROLLER_ERROR, M1_CARD_ERROR, M1_OCR_TIMEOUT, M1_BAD_OCR,
    M1_BAD_RCA, M1_NOT_RESET, M1_CIS_RANGE, M1_CIS_FORMAT, M1_CIS_LIMIT,
    M1_NO_MANFID, M1_UNSUPPORTED_CARD, M1_FUNCTION_TIMEOUT,
    M1_FIFO_TIMEOUT, M1_DATA_TIMEOUT, M1_BAD_CHIP_ID, M1_BAD_ARGUMENT,
    M1_CLOCK_UNSUPPORTED, M1_CLOCK_VERIFY, M1_WIDTH_UNSUPPORTED, M1_WIDTH_VERIFY
} M1Error;
typedef enum {
    M1_STAGE_HOST, M1_STAGE_RESET, M1_STAGE_IDLE, M1_STAGE_OCR,
    M1_STAGE_RCA, M1_STAGE_SELECT, M1_STAGE_CCCR, M1_STAGE_CIS,
    M1_STAGE_FBR, M1_STAGE_FUNCTION, M1_STAGE_CHIP, M1_STAGE_DONE, M1_STAGE_DATA_CLOCK, M1_STAGE_DATA_WIDTH
} M1Stage;
typedef struct {
    void *ctx;
    uint16_t (*read16)(void *, uint16_t);
    uint32_t (*read32)(void *, uint16_t);
    void (*write16)(void *, uint16_t, uint16_t);
    uint32_t (*ticks)(void *);
    bool (*service)(void *);
    void (*stage)(void *, M1Stage);
    void (*reset)(void *, bool asserted);
    void (*select_atheros)(void *);
    uint32_t ticks_per_ms;
} M1Io;
typedef struct {
    uint32_t cis;
    uint16_t block_size;
    uint8_t interface_code, extended_interface;
} M1Function;
typedef struct {
    M1Error error;
    M1Stage stage;
    uint32_t elapsed_ticks, ocr, chip_id;
    uint32_t last_arg, last_response, last_status, last_error_status;
    uint32_t commands, direct_read_bytes, direct_write_bytes;
    uint32_t pio_read_bytes, pio_write_bytes, data_commands_ok;
    uint16_t controller_revision, controller_ports, rca, vendor, device;
    uint16_t function0_max_block;
    uint8_t cis_speed;
    uint32_t cis_max_hz, data_clock_hz;
    uint16_t data_clock_reg;
    bool data_clock_verified;
    uint8_t width_bus_before, width_bus_after, width_caps_before, width_caps_after;
    uint8_t data_bus_width;
    uint16_t data_option;
    bool data_width_attempted, data_width_verified;
    uint8_t revision, sd_revision, capabilities, num_functions;
    uint8_t io_enable, io_ready, irq_enable, bus_interface;
    uint16_t last_command;
    uint32_t common_cis;
    /* Bounded parser evidence: last header and first empty entry, no strings. */
    uint32_t cis_tuple_address, cis_first_empty_address;
    uint16_t cis_tuple_count, cis_empty_tuples;
    uint8_t cis_tuple_id, cis_tuple_length, cis_first_empty_id;
    bool cis_tuple_id_valid, cis_tuple_length_valid;
    bool identity_valid, chip_id_valid, quiesced;
    M1Function functions[7];
} M1Result;

#define M1_COMMAND_MS 250u
#define M1_PROBE_MS 8000u
#define M1_SERVICE_MAX_MS 3600000u
#define M1_CIS_BYTES 1024u
#define M1_CIS_TUPLES 64u
/* Borrowed only inside continuation, after identification and before safe stop.
   One ARM11 application owner; no ISR/DMA/allocations. Byte-mode transfers are
   1..512 bytes; callers must retain buffers until return. Every transfer uses
   the proven command deadline; bootstrap has a 60 s total bound. A one-shot
   begin_service transition can extend only the identified continuation. */
typedef struct {
    void *ctx;
    M1Error (*transfer)(void *, bool write, uint32_t address, uint8_t *, size_t);
    M1Error (*direct)(void *, bool write, uint32_t address, uint8_t *);
    uint32_t (*ticks)(void *);
    bool (*cancel)(void *);
    uint32_t ticks_per_ms;
    /* One-shot after successful identification/bootstrap. Cannot pet a deadline;
     * 0 means persistent service; nonzero is a finite diagnostic deadline.
     * Per-command250ms and initial8s remain unchanged. */
    bool (*begin_service)(void *,uint32_t milliseconds);
    /* One-shot fixed /16 clock, known AR6014 only, CIS-limited. Caller waits for
     * validated firmware/scan readiness. Failure is terminal for this session. */
    M1Error (*data_clock)(void *);
    /* Fixed four-bit switch after verified data clock. On error reset/stop,
     * never submit data with mismatched host/card widths. */
    M1Error (*data_width)(void *);
} M1Link;
typedef void (*M1Continuation)(const M1Link *, const M1Result *, void *);
M1Error m1_session(const M1Io *io, M1Result *result, M1Continuation run, void *ctx);
M1Error m1_probe(const M1Io *io, M1Result *result);
const char *m1_error_name(M1Error error);
const char *m1_stage_name(M1Stage stage);

/* Checked wire construction; never masks invalid caller input into validity. */
bool m1_cmd52_arg(bool write, unsigned function, uint32_t address,
                  uint8_t value, uint32_t *arg);
bool m1_cmd53_arg(bool write, unsigned function, uint32_t address,
                  bool increment, size_t bytes, uint32_t *arg);

/* Native wrapper checks MCU model before any radio/controller mutation. */
M1Error m1_probe_native(M1Result *result, bool (*service)(void),
                        void (*stage)(M1Stage));
M1Error m1_session_native(M1Result *result, bool (*service)(void),
                         void (*stage)(M1Stage), M1Continuation run, void *ctx);
