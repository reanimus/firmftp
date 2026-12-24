OUTPUT_FORMAT("elf32-littlearm", "elf32-bigarm", "elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(_start)

PHDRS
{
	ui     PT_LOAD FLAGS(5) /* DSP UI code: Read | Execute */;
	code   PT_LOAD FLAGS(5) /* Read | Execute */;
	rodata PT_LOAD FLAGS(4) /* Read */;
	fcramcode PT_LOAD FLAGS(5);
	fcram  PT_LOAD FLAGS(4) /* Fonts and TZif data in reserved FCRAM */;
	data   PT_LOAD FLAGS(6) /* Read | Write */;
}

SECTIONS
{
    /* Fourth FIRM load image: code then page-separated immutable assets.
       The 2 MiB reservation is outside the heap and below the guarded stack. */
    .fcram_text 0x27C00000 : ALIGN(4096) {
        __fcram_text_start__ = .;
        /* Application-only helpers run after MMU/heap initialization. */
        *runtime_stats.o(.text .text.*)
        *app_diagnostics.o(.text .text.*)
        *battery_guard.o(.text .text.*)
        /* Manual time sync runs only once the network is up. */
        *net_time.o(.text .text.*)
        *event_log.o(.text .text.*)
        *service_log.o(.text .text.*)
        *settings.o(.text .text.*)
        *timezone.o(.text .text.*)
        *libstdc++.a:*(.text .text.*)
        /* Decimal parsing pulled in by SVG; not used during native startup. */
        *libg.a:libc_a-strtod.o(.text .text.*)
        *libg.a:libc_a-mprec.o(.text .text.*)
        *libg.a:libc_a-gdtoa*.o(.text .text.*)
        *libfirmftp_lvgl.a:*(.text .text.*)
        *app_ui*.o(.text .text.*)
        . = ALIGN(4096);
        __fcram_text_end__ = .;
    } :fcramcode
    .fcram_rodata : ALIGN(4096) {
        __fcram_rodata_start__ = .;
        *libstdc++.a:*(.rodata .rodata.*)
        __timezone_start__ = .;
        KEEP(*(.timezone))
        __timezone_end__ = .;
        . = ALIGN(4);
        __font_rodata_start__ = .;
        *libfirmftp_lvgl.a:lv_font_montserrat_*.o(.rodata .rodata.*)
        __font_rodata_end__ = .;
        /* Widget descriptors, UI/zone tables and TLS metadata are read only
           and first used after FCRAM setup. Leave scarce DSP pages for code. */
        *libfirmftp_lvgl.a:*(.rodata .rodata.*)
        *app_ui*.o(.rodata .rodata.*)
        *timezone.o(.rodata .rodata.*)
        *ssl_*.o(.rodata .rodata.*)
        *x509*.o(.rodata .rodata.*)
        /* Read-only protocol strings, public roots and crypto lookup tables.
           These share the existing non-executable reservation with fonts. */
        *(.rodata.str1.*)
        *update_ca.o(.rodata .rodata.*)
        *aes.o(.rodata .rodata.*)
        *ecp_curves.o(.rodata .rodata.*)
        . = ALIGN(4096);
        __fcram_rodata_end__ = .;
    } :fcram
    ASSERT(__timezone_end__ > __timezone_start__, "Missing embedded timezone database")
    ASSERT(__font_rodata_end__ > __font_rodata_start__, "Missing FCRAM font constants")
    ASSERT(lv_font_montserrat_10 >= __font_rodata_start__ && lv_font_montserrat_10 < __font_rodata_end__, "Font 10 is outside FCRAM constants")
    ASSERT(lv_font_montserrat_12 >= __font_rodata_start__ && lv_font_montserrat_12 < __font_rodata_end__, "Font 12 is outside FCRAM constants")
    ASSERT(lv_font_montserrat_14 >= __font_rodata_start__ && lv_font_montserrat_14 < __font_rodata_end__, "Font 14 is outside FCRAM constants")
    ASSERT(lv_font_montserrat_16 >= __font_rodata_start__ && lv_font_montserrat_16 < __font_rodata_end__, "Font 16 is outside FCRAM constants")
    ASSERT(lv_font_montserrat_20 >= __font_rodata_start__ && lv_font_montserrat_20 < __font_rodata_end__, "Font 20 is outside FCRAM constants")
    ASSERT(__timezone_start__ >= __newlib_heap_end, "Timezone overlaps heap")
    ASSERT(__fcram_rodata_end__ <= 0x27E00000, "FCRAM image exceeds 2 MiB reservation")

	/* =========== CODE section =========== */

	PROVIDE(__start__ = 0x1FF89000);
	. = 0x1FF00000;
    __ui_start__ = .;
    .ui_text : {
        *libfirmftp_lvgl.a:*(.text .text.*)
        *app_ui*.o(.text .text.*)
        /* HTTPS/X.509 and the existing PSA primitives execute from the same
           bounded, read-only DSP mapping as LVGL. No new FIRM load section. */
        *ssl_*.o(.text .text.*)
        *x509*.o(.text .text.*)
        *pk*.o(.text .text.*)
        *bignum*.o(.text .text.*)
        *ecp*.o(.text .text.*)
        *rsa*.o(.text .text.*)
        *psa_crypto.o(.text .text.*)
        /* AEAD ciphers, SHA-384/512, ECDSA and DER parsing serve only the
           updater. Keep them with the rest of its code and out of AXI. */
        *psa_crypto_aead.o(.text .text.*)
        *chacha20.o(.text .text.*)
        *poly1305.o(.text .text.*)
        *chachapoly.o(.text .text.*)
        *gcm.o(.text .text.*)
        *sha512.o(.text .text.*)
        *ecdsa.o(.text .text.*)
        *asn1parse.o(.text .text.*)
        *net_https.o(.text .text.*)
        *update.o(.text .text.*)
        *update_http.o(.text .text.*)
        *app_update.o(.text .text.*)
        . = ALIGN(0x1000);
    } : ui
    __ui_pages__ = (. - __ui_start__) / 0x1000;
    __dsp_constants_start__ = .;
	. = __start__;

	.text ALIGN(0x1000) :
	{
		/* .init */
		KEEP( *(.crt0) )
		KEEP( *(.init) )
		. = ALIGN(4);

		/* .text */
		*(.text)
		*(.text.*)
		*(.glue_7)
		*(.glue_7t)
		*(.stub)
		*(.gnu.warning)
		*(.gnu.linkonce.t*)
		. = ALIGN(4);

		/* .fini */
		KEEP( *(.fini) )
		. = ALIGN(4);
	} : code = 0xFF

	/* =========== RODATA section =========== */

	. = ALIGN(0x1000);
	__text_pages__ = (. - __start__) / 0x1000;

	/* Keep AXI writable state immediately after code. Constants have their own
	   FIRM section in ARM-mapped DSP RAM; the last DSP page remains a guard. */
	__axi_data_start__ = .;
	. = __dsp_constants_start__;
	__rodata_start__ = .;
	.rodata :
	{
		*(EXCLUDE_FILE (*lv_font_montserrat_*.o) .rodata .rodata.*)
		*(.roda)
		*all.rodata*(*)
		*(.gnu.linkonce.r*)
		SORT(CONSTRUCTORS)
		. = ALIGN(4);
	} : rodata = 0xFF

	.ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } : rodata
	__exidx_start = .;
	ARM.exidx : { *(.ARM.exidx* .gnu.linkonce.armexidx.*) } : rodata
	__exidx_end = .;

	/* =========== DATA section =========== */

	. = ALIGN(0x1000);
	__rodata_pages__ = (. - __rodata_start__) / 0x1000;

	ASSERT(. <= 0x1FF7F000, "DSP constants exceed usable RAM")
	. = __axi_data_start__;
	__data_start__ = .;
	.data :
	{
		*(.data)
		*(.data.*)
		*(.gnu.linkonce.d*)
		CONSTRUCTORS
		. = ALIGN(4);
	} : data = 0xFF

	.tdata ALIGN(4) :
	{
		__tdata_lma = .;
		*(.tdata)
		*(.tdata.*)
		*(.gnu.linkonce.td.*)
		. = ALIGN(4);
		__tdata_lma_end = .;
	} : data = 0xFF

	.tbss ALIGN(4) :
	{
		*(.tbss)
		*(.tbss.*)
		*(.gnu.linkonce.tb.*)
		*(.tcommon)
		. = ALIGN(4);
	} : data = 0xFF

	.preinit_array ALIGN(4) :
	{
		PROVIDE (__preinit_array_start = .);
		KEEP (*(.preinit_array))
		PROVIDE (__preinit_array_end = .);
	} : data = 0xFF

	.init_array ALIGN(4) :
	{
		PROVIDE (__init_array_start = .);
		KEEP (*(SORT(.init_array.*)))
		KEEP (*(.init_array))
		PROVIDE (__init_array_end = .);
	} : data = 0xFF

	.fini_array ALIGN(4) :
	{
		PROVIDE (__fini_array_start = .);
		KEEP (*(.fini_array))
		KEEP (*(SORT(.fini_array.*)))
		PROVIDE (__fini_array_end = .);
	} : data = 0xFF

	.ctors ALIGN(4) :
	{
		KEEP (*crtbegin.o(.ctors)) /* MUST be first -- GCC requires it */
		KEEP (*(EXCLUDE_FILE (*crtend.o) .ctors))
		KEEP (*(SORT(.ctors.*)))
		KEEP (*(.ctors))
	} : data = 0xFF

	.dtors ALIGN(4) :
	{
		KEEP (*crtbegin.o(.dtors))
		KEEP (*(EXCLUDE_FILE (*crtend.o) .dtors))
		KEEP (*(SORT(.dtors.*)))
		KEEP (*(.dtors))
	} : data = 0xFF

	__bss_start__ = .;
	.bss ALIGN(4) (NOLOAD):
	{
		*(.dynbss)
		*(.bss)
		*(.bss.*)
		*(.gnu.linkonce.b*)
		*(COMMON)
		. = ALIGN(4);

		/* Reserve space for the TLS segment of the main thread */
		__tls_start = .;
		. += + SIZEOF(.tdata) + SIZEOF(.tbss);
		__tls_end = .;
	} : data
	__bss_end__ = .;

	__end__ = ABSOLUTE(.) ;

    /* Fixed Old-3DS FCRAM arena. Initialized explicitly after native startup,
       excluded from FIRM load sections and the AXI allocator/BSS span. */
    .ftp_work 0x20000000 (NOLOAD) : {
        __ftp_work_start = .;
        *(.ftp_work)
        . = ALIGN(32);
        __ftp_work_end = .;
    } :NONE
    ASSERT(__ftp_work_end <= 0x20200000, "FTP FCRAM arena overflow")

    /* Newlib owns 122 MiB below the timezone reservation. Keep every allocation
       within ARM9 IPC's shared range on both console families. No bytes are
       loaded from FIRM or cleared during startup. Set both fake_heap bounds
       after MMU setup and before constructors or any other malloc user. */
    .newlib_heap 0x20200000 (NOLOAD) : ALIGN(32) {
        __newlib_heap_start = .;
        . += 0x7A00000;
        __newlib_heap_end = .;
    } :NONE
    ASSERT(__newlib_heap_start >= __ftp_work_end, "FCRAM arenas overlap")
    ASSERT(__newlib_heap_end == 0x27C00000, "Unexpected newlib heap bounds")

    /* Guarded core-0 application stack. The enclosing MiB is excluded from
       newlib; MMU setup maps only these 16 pages, read/write and execute-never.
       Startup switches SP only after setupMmu returns, before constructors. */
    .app_stack 0x27E01000 (NOLOAD) : ALIGN(4096) {
        __app_stack_start = .;
        . += 0x10000;
        __app_stack_end = .;
    } :NONE
    ASSERT(__app_stack_start == 0x27E00000 + 4096, "Missing stack guard")
    ASSERT(__app_stack_end == 0x27E11000, "Unexpected application stack bounds")
    ASSERT(__fcram_rodata_end__ <= __app_stack_start - 4096, "Stack overlaps constants")



	/* ==================
	   ==== Metadata ====
	   ================== */

	/* Discard sections that difficult post-processing */
	/DISCARD/ : { *(.group .comment .note) }

	/* Stabs debugging sections. */
	.stab          0 : { *(.stab) }
	.stabstr       0 : { *(.stabstr) }
	.stab.excl     0 : { *(.stab.excl) }
	.stab.exclstr  0 : { *(.stab.exclstr) }
	.stab.index    0 : { *(.stab.index) }
	.stab.indexstr 0 : { *(.stab.indexstr) }

	/* DWARF debug sections.
	   Symbols in the DWARF debugging sections are relative to the beginning
	   of the section so we begin them at 0. */

	/* DWARF 1 */
	.debug          0 : { *(.debug) }
	.line           0 : { *(.line) }

	/* GNU DWARF 1 extensions */
	.debug_srcinfo  0 : { *(.debug_srcinfo) }
	.debug_sfnames  0 : { *(.debug_sfnames) }

	/* DWARF 1.1 and DWARF 2 */
	.debug_aranges  0 : { *(.debug_aranges) }
	.debug_pubnames 0 : { *(.debug_pubnames) }

	/* DWARF 2 */
	.debug_info     0 : { *(.debug_info) }
	.debug_abbrev   0 : { *(.debug_abbrev) }
	.debug_line     0 : { *(.debug_line) }
	.debug_frame    0 : { *(.debug_frame) }
	.debug_str      0 : { *(.debug_str) }
	.debug_loc      0 : { *(.debug_loc) }
	.debug_macinfo  0 : { *(.debug_macinfo) }
}

/* Keep the final AXI page for donor fallback vectors and secondary-core
   temporary stacks, even though newlib no longer uses the AXI remainder. */
ASSERT(__end__ <= 0x1FFFF000, "ARM11 image overlaps reserved AXI page")
