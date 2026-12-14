ENTRY(_entrypoint_)
GROUP(libgcc.a libc.a libm.a)

/* Forces a particular cache-line alignment, for stability
	(reduce impact of "performance lottery")

	The particular values used were just ones that seem to
	give good performance, but further tinkering may be desirable.

	. = ALIGN(32);
	. += (OFFSET);

	The emulator's performance seems very sensitive to the location of
	some functions, so we specify their alignment precisely simply for
	stability.

	The performance lottery is also influenced by branch prediction.
	Branch prediction seems to be based on bits modulo 0x1000, so this
	provides extra stability:

	. = ALIGN(0x1000);
*/

SECTIONS
{
	.text :
	{
		__text_start__ = .;
		*(.entry)
		build/libs/pdnewlib/pdnewlib.o(.text)

		. = ALIGN(32);
		build/src/script.o(.text)
		build/src/script.o(.text.*)

		. = ALIGN(0x1000); . += 0x5A0;
		*(.text.main)

		. = ALIGN(32);
		*(.text.tick)

		. = ALIGN(0x1000); . += 0x720;
		*(.text.cb)
		*(.text.cb_rare)

		. = ALIGN(32);
		build/*(.text)
		build/*(.text.*)

		. = ALIGN(32);
		/* libc */
		*(.text)
		*(.text.*)

		/* code to copy to TCM, seemingly runs faster */
		. = ALIGN(0x1000);
		. += 0xDE6;
		/* Core split: interp block (hot: short helpers + interpreter) and batch
		 * block (batch-level: step_cpu/run_frame) relocate independently into
		 * separate pockets. */
        __itcm_dmg_start = .;
			*(.itcm.dmg.short)
			. = ALIGN(32); . += 0x6;
			*(.itcm.dmg.interp)
        __itcm_dmg_interp_end = .;
		. = ALIGN(32);
        __itcm_dmg_cb_start = .;
			*(.itcm.dmg.cb)
        __itcm_dmg_cb_end = .;
		. = ALIGN(32);
        __itcm_dmg_batch_start = .;
			*(.itcm.dmg)
			. = ALIGN(32);
			*(.itcm.dmg.draw)
			*(.itcm.dmg.*)
        __itcm_dmg_batch_end = .;
        __itcm_dmg_end = .;

		. = ALIGN(0x1000);
		. += 0xDE6;
        __itcm_cgb_start = .;
			*(.itcm.cgb.short)
			. = ALIGN(32); . += 0x6;
			*(.itcm.cgb.interp)
        __itcm_cgb_interp_end = .;
		. = ALIGN(32);
        __itcm_cgb_cb_start = .;
			*(.itcm.cgb.cb)
        __itcm_cgb_cb_end = .;
		. = ALIGN(32);
        __itcm_cgb_batch_start = .;
			*(.itcm.cgb)
			. = ALIGN(32);
			*(.itcm.cgb.draw)
			*(.itcm.cgb.*)
        __itcm_cgb_batch_end = .;
        __itcm_cgb_end = .;

		/* draw cluster: relocated into main DTCM pool*/
		. = ALIGN(32);
        __draw_dmg_start = .;
			*(.dtcm.draw.dmg)
			*(.dtcm.draw.dmg.*)
        __draw_dmg_end = .;
		. = ALIGN(32);
        __draw_cgb_start = .;
			*(.dtcm.draw.cgb)
			*(.dtcm.draw.cgb.*)
        __draw_cgb_end = .;

		/* rare cluster: HALT/STOP etc. + HDMA; own DTCM pocket placement */
		. = ALIGN(32);
        __rare_dmg_start = .;
			*(.rare.dmg)
			*(.rare.dmg.*)
        __rare_dmg_end = .;
		. = ALIGN(32);
        __rare_cgb_start = .;
			*(.rare.cgb)
			*(.rare.cgb.*)
        __rare_cgb_end = .;

		/* HLE cluster (CGB only): poll-loop verdict miss/analyze + gated read */
		. = ALIGN(32);
        __hle_cgb_start = .;
			*(.hle.cgb)
			*(.hle.cgb.*)
        __hle_cgb_end = .;

		/* APU clusters: apu_write = emu-interface write path (both sound modes);
		 * apu_sample_gen = sample generation engines + audio callback. Untemplated,
		 * own DTCM pocket placement each. */
		. = ALIGN(32);
        __apu_write_start = .;
			*(.apu_write)
			*(.apu_write.*)
        __apu_write_end = .;
		. = ALIGN(32);
        __apu_sample_gen_start = .;
			*(.apu_sample_gen)
			*(.apu_sample_gen.*)
        __apu_sample_gen_end = .;

		. = ALIGN(32);
		__rare_start__ = .;
		*(.rare.cb)
		*(.rare)

		KEEP(*(.init))
		KEEP(*(.fini))

		/* .ctors */
		*crtbegin.o(.ctors)
		*crtbegin?.o(.ctors)
		*(EXCLUDE_FILE(*crtend?.o *crtend.o) .ctors)
		*(SORT(.ctors.*))
		*(.ctors)

		/* .dtors */
 		*crtbegin.o(.dtors)
 		*crtbegin?.o(.dtors)
 		*(EXCLUDE_FILE(*crtend?.o *crtend.o) .dtors)
 		*(SORT(.dtors.*))
 		*(.dtors)

		. = ALIGN(32);

		__rodata_start__ = .;
		/* separate the audio rodata for stability */
		build/minigb_apu/*(.rodata*)
		. = ALIGN(32); . += 0xC;
		*(.rodata*)

		KEEP(*(.eh_frame*))
	}

	.data :
	{
		__etext = .;

		. = ALIGN(32);

		__data_start__ = .;
		*(vtable)
		*(.data*)

		. = ALIGN(4);
		/* preinit data */
		PROVIDE_HIDDEN (__preinit_array_start = .);
		KEEP(*(.preinit_array))
		PROVIDE_HIDDEN (__preinit_array_end = .);

		. = ALIGN(4);
		/* init data */
		PROVIDE_HIDDEN (__init_array_start = .);
		KEEP(*(SORT(.init_array.*)))
		KEEP(*(.init_array))
		PROVIDE_HIDDEN (__init_array_end = .);

		. = ALIGN(4);
		/* finit data */
		PROVIDE_HIDDEN (__fini_array_start = .);
		KEEP(*(SORT(.fini_array.*)))
		KEEP(*(.fini_array))
		PROVIDE_HIDDEN (__fini_array_end = .);

		. = ALIGN(4);
		/* All data end */
		__data_end__ = .;

	}

	.bss :
	{
		. = ALIGN(32);
		__bss_start__ = .;
		*(.bss*)
		*(COMMON)
		*(COM)
		. = ALIGN(4);
		__bss_end__ = .;
	}

  /DISCARD/ :
  {
		*(.ARM.exidx)
  }

}
