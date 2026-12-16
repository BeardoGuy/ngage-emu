# Accuracy ledger

Every behaviour that is not yet exact, or that rests on an assumption, is
listed here. An item leaves the list only when it is implemented from a
primary source or measured on a real N-Gage.

## CPU (ARM920T)

| Item | Current behaviour | Source / plan |
| --- | --- | --- |
| Instruction timing | ARM9TDMI TRM issue cycles, load-use interlocks per register | values tagged [CAL] in `timing.h` need measuring |
| Multiply timing | base + Booth steps of Rs | [CAL] |
| LDM/STM timing | max(n, 2) cycles, +4 when PC is loaded | [CAL] |
| STR/STM of PC | stores PC + 12 | believed correct for ARM9TDMI, to verify |
| MULS / MULLS C flag | left unchanged (ARMv4: UNPREDICTABLE) | verify on hardware |
| MSR writing T | ignored and logged (UNPREDICTABLE) | verify |
| Unaligned LDRH | aligned read, logged | verify |
| Registers at reset | zero (UNPREDICTABLE on hardware) | deterministic by choice |
| CP14 debug channel | reads 0 (no debugger) | correct without JTAG |
| CPU ID | 0x54029152 (TI ARM915T r2), cache type 0x05109149 [DEV] | the ARM915T matches TI's ARM925T (ARM9TDMI core, 16 KB I / 8 KB D caches, 2-way) [EXT]: its cache maintenance operations are still to model from the ARM925T reference |

## Memory system

| Item | Current behaviour | Plan |
| --- | --- | --- |
| I-cache / D-cache | cacheable accesses cost no memory cycles ("always hit"); maintenance ops are no-ops | full 64-way model with round-robin/random replacement, lockdown and cache-visible effects (stale data, self-modifying code) |
| Write buffer | bufferable writes cost nothing at issue | 16-entry buffer draining at bus speed |
| FCSE | applied whether or not the MMU is on | verify |
| Page table walk cost | two bus reads, uncached | correct in principle; costs depend on SDRAM timing |
| TLB replacement | round-robin from the lockdown base | ARM920T TRM |

## Machine

| Item | Current behaviour | Plan |
| --- | --- | --- |
| Physical map | [ROM] from the firmware files and the bootstrap's region table for the three-chip layout: flash chips at 0x00000000, 0x02000000, 0x04000000; SDRAM 16 MB at 0x0A000000; memory controller 0x08000000; peripheral window 0x0C000000 (2 MB, kernel virtual 0x58000000) | 0x06000000 (probed, no chip) and 0x0D000000 not identified yet |
| Flash | all three chips filled from the Nokia firmware files, AMD command interface (reset, autoselect, word program, chip and 64 KB sector erase [HYP sector size]) and the Intel lock/status commands the Symbian driver uses. A sector erase takes the data sheet's typical 0.4 s [DS]; while it runs, its bank (2 MB [DS]) reads the status bits medint.pdd polls (DQ7 0, DQ6 and DQ2 toggling, DQ3 1), and erase suspend (0xB0) and resume (0x30) work. The phone's writes are kept between runs: blocks that differ from the installed firmware go to FLASH-CHANGES.BIN (`--fresh` ignores and keeps nothing; installing firmware deletes it). Burst mode not yet | measure erase and program times; the real sector map (the C: driver uses 16 KB blocks in the top 64 KB of chip 1); [HYP] the 50 µs erase-start window (DQ3 0) |
| Flash chip identification | [ROM] the bootstrap accepts 257E/2502/2500 or 267E/2602/2600 with word 03 bit 0 clear for the NEM-4 layout; the emulator answers 257E/2502/2500, 0010 [HYP] | read the chip IDs on a real NEM-4 |
| On-chip RAM | [HYP] 64 KB at 0x0C000000; the bootstrap runs its memory-retuning code from 0x0C004748 | confirm the size on the device |
| Flash / SDRAM / on-chip RAM wait states | 4/2, 4/1, 1/1 cycles, placeholders | from the memory-controller registers the bootstrap writes |
| Memory controller | [ROM] registers +00 +04 +08 +10..+1C stored; their effect on wait states not modelled. The kernel also reads +40 (a reset-cause value: ekern export 0x50321CE8 keeps bits 1 and 7-9, EStart asks for it), reads and clears +44, and writes four 6-bit fields to +50. [HYP] All read 0 (no reset cause, as after a plain power-on) | decode the fields; read +40 on a phone |
| Interrupt controller | [ROM] 3 banks of 32 sources at 0x0C120100 (IRQ) and 0x0C1201C0 (FIQ): +08 enable (write 1s), +0C disable, +10 pending, +14 lowest pending + 1; drives the CPU's IRQ/FIQ lines. Reading +14 acknowledges a timer source; a source held by an interrupt group stays until the group's handler clears it [HYP], because ENOS's idle loop polls +14 with interrupts masked [ROM] | source numbering, acknowledge, priorities |
| Interrupt groups | [ROM] 7 groups of 16 lines (pending, disable, enable registers at 0x0C1500xx/0x0C1501xx). Groups 0 and 1 hold FIQ source 26, groups 2 to 6 hold source 25 [HYP: from the kernel bindings ENOS makes]. Group 2 bits 12, 13 and 14 (ids 0x403, 0x402, 0x401) are ENOS's software interrupts for deferred calls [ROM: ENOS enables the bit to request one, its handler disables it again] and read as always pending [HYP]. Bit 12 carries the Symbian helper driver's requests to ENOS (EStart's start-up query) | confirm on hardware |
| Interrupt numbering | [ROM] bank 0 sources follow the kernel's interrupt name list (ekern 0x5032366C): Timer0-5 = 0-5, DMA0-7 = 6-13, FlashCopyRdy 14, LCDBuffer 15, Ir4M 16-20, MMCDataIdle 21, MMCDataRdy 22, MMCCmdIdle 23, MMCCmdRdy 24, CTSI_IRQ 25, CTSI_FIQ 26, APIIOAbort 27, APIMissAlign 28, GPIO0Low 29 onwards. Kernel interrupt ids are 93 + source for IRQs (dispatch 0x5032287C) | none needed |
| MMC controller and card | [ROM] registers from epbus.dll (see mmc.h): command +1C, argument +20, control +04 (bit 0 start, bits 2-4 response format), status +18, responses read from +20 most significant word first. A command takes 2000 cycles [HYP]. The card answers the identification commands (0, 1, 2, 3, 7, 9, 10, 13, 15, 16); the slot is empty for now, so they time out | data transfers and DMA, then the application directory as the card |
| LCD interface | [ROM] 0x0C121200: +00 configuration (0x0920xxxx command, 0x0924nnnn nnnn+1 parameter bytes, 0x8924nnnn picture data, 0x0784xxxx/0x0780xxxx read-back), +04 control (bit 2 idle), +08 data. Read-back of +08 returns 0xFF [HYP], which gives lcd.ldd its own defaults (setting 72, status bits). The commands look like an Epson controller's (0x15/0x75 column/page address, 0x5C write memory, 0x94 sleep out, 0xAF display on). [EXT] picture words carry two 4:4:4 pixels in their low 12 bits, low half first; [HYP] written from the top left after 0x5C; the address window is not decoded yet | decode the window parameters; check the pixel format on a phone (picture data is 12-bit: 0xD680 bytes for 176x208) |
| DMA controller | [ROM] seven channels of 16 registers at 0x0C120300 + 0x40·n (the kernel refuses channel 7 and up), 4 bits per channel at 0x0C120060 (set +64, clear +68). Programmed by lcd.ldd for the picture: +14 source, +20 destination (0x10xxxxxx = the peripheral at 0x0Cxxxxxx [EXT]), +18/+24 steps, +2C count, +08 = 2 starts. [EXT] +2C is 32-bit words minus one towards the LCD, bytes for the card port; [HYP] the copy happens at the end, 150 ns per word later, then +08 reads 0 and bank 0 source 6 + n (the kernel's DMAn) is raised | the other registers (+04, +10, +1C, +28), byte and halfword transfers, real transfer timing |
| C: drive | [ROM] medint.pdd and ELocal.fsy keep C: (LFFS) in flash chip 1 from 0x400000 (0x02400000). When it will not mount, EStart (0x503EEB40) asks ENOS for the "AUX start-up reason" and formats C: only for 105; otherwise it puts a RAM drive on C:, and Starter then stops because C: is not flash. ENOS keeps that reason in its permanent memory (item 0xD4/3), which is blank in the firmware files, so it uses 100. [HYP] stand-in: while the C: area is erased, that default reads 105 (machine.c), so the phone formats C: itself on its first boot; the result is kept (see Flash) | dump C: and the permanent memory (chip 0 0x770000-0x7FFFFF, blank in FLASH.BIN; the phone writes 0x7F0000) from a phone and compare |
| FBUS events | [ROM] 0x0C150514: euart1.pdd waits for bit 2 after emptying the transmit FIFO, with interrupts off, and acknowledges bit 4 by writing it. [HYP] bit 2 = transmission finished, always 1 as nothing is sent; written 1s clear | the rest of the port, when a serial cable is modelled |
| Software reset | [ROM] ENOS's reset routine (0x514C1138) stores its reason, writes 4 (8 for reason 12) to 0x0C150000 and loops; the kernel also writes 4 there during a normal boot, so what resets the phone is unknown ([HYP] a watchdog). The emulator keeps looping there | find the reset mechanism and model it (and power-off) |
| SIM interface | [ROM] the UART at 0x0C150800 as ENOS's driver uses it: status +00 (write 1 to clear: 0x04 send more, 0x08 sent, 0x10 receive count reached), receive count +08, data +0C; one character every 12 ETU of 372 clocks at 3.25 MHz [SPEC]. Card power and pins through UEM register 8: [HYP] top bits 01 = pins (bit 1 clock, bit 0 reset); 10 starts the UEM's SIM timeout timer, which is not modelled. +06, +0E and +10 read 0 [HYP] | the error bits (0x23), the +0E counter, parity and convention changes; the UEM timer |
| SIM card | A made-up test card (simcard.c): test-network IMSI 001 01, PIN off, 1.8 V and 3 V technology, the GSM 11.11 files ENOS reads at start-up. RUN GSM ALGORITHM answers with fake values, so no real network would accept it | more files if the phone asks for them |
| DSP | Not emulated. A stand-in plays the DSP's side of the MDI mailboxes: it registers as PhoNet device 0x7C once ENOS has set up the mailboxes, takes and logs ENOS's messages, and answers only ENOS's link check (resource 0xDA: without an answer ENOS resets the phone, reason 9) with the frame turned around and message id + 1 [HYP] | **To do:** emulate the DSP core and run its real code (loaded by ENOS from flash 0xA000); needed for sound and anything else the DSP does |
| Timers | [ROM] 6 timers at 0x0C120A00 + 0x20·n: mode +04, served +08, prescaler +0C, counter +10, postscaler +18. Mode 2 counts at the 26 MHz system clock [ROM-derived]: the kernel loads timer 0 with 406250 for its 1/64 s tick (handler ekern 0x503225B0, 15625 µs a tick). Timer 1 in mode 1 is the kernel's millisecond timer, loaded with ms × 26000 (ekern 0x50322B74), so it also counts at 26 MHz [HYP]. Other timers in mode 1 count at 32768 Hz [DEV: timer 5 at about 32 kHz] | measure timer 1 and the mode-1 timers on a phone |
| UEM ADC | [ROM] channel in bits 11-15 of UEM register 0x19, result in 0x1A. Channel 13 (battery BSI resistor) reads 0x1E0, a normal Nokia battery: 5-93 is the factory test jig and puts ENOS in LOCAL mode with no user interface [ROM]. Channel 25 (battery voltage) reads 0x28A, 3.9 V at the 6.0 mV a step ENOS uses [ROM]. Other channels read 0 [HYP] | real readings from a phone; temperature and charger channels |
| Power key | [HYP] UEM register 0x1F bit 1 reads 1 (key held) for the first 1.5 s after reset, the bootstrap's check that the user is still holding the key; then released | wire to a host key so the phone can be switched off and on |
| UEM loop-backs | [ROM] for ENOS's power-on self-tests: with a loop bit set, a GENIO output comes back on an input. AUX_DA A0 to A1 (UEM 0x0A bit 3), EAR_DATA A2 to A3 (UEM 0x1B bit 10), TX_IQ_DP and SIM_CLK B0 to B1 (UEM 0x0C bit 5, only while B2 is high). Any failure makes ENOS stop with SELFTEST_FAIL:FATAL | none needed |
| Clock register pair | [ROM] 0x0C120014 / 0x0C120018, written together by the kernel; the registers Pulse changes | decode (see PULSE.md) |
| CPU clock | 26 MHz from reset (system clock, per the service manual); host pacing follows `cpu_hz` | set `cpu_hz` from the MCU DPLL registers once decoded (see PULSE.md) |
| Everything else in the ASIC | strict mode stops on the first access to an unmodelled register | discovered from the ROM |
