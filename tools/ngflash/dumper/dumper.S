@ ngdump: reads the phone's flash and sends it out of the FBUS port.
@
@ Runs from the kernel's entry: ngdump.py replaces the kernel's first
@ instruction (flash 0x321054, ROM 0x50321054) with a branch to ROM
@ 0x511B5000 (flash 0x046B5000, the free space after the main ROM) and
@ puts this code there. That is about 2.6 s after power-on, with the MMU
@ on and the bootstrap's page tables. The reset vector cannot be used:
@ the boot checks sector 0 and a changed sector 0 never runs normally
@ (docs/FLASHING.md section 12).
@
@ Build (the Symbian SDK's GNU as 2.9 is enough):
@   as -mthumb-interwork -o dumper.o dumper.S
@   objcopy -O binary -R .data -R .bss dumper.o ngdump.bin
@ ngdump.py checks the result against the MD5 of the binary that was
@ tested on a phone, and patches only the region table.
@
@ Register use and values come from the ROM (see docs/FLASHING.md):
@   ASIC peripherals at virtual 0x58150000 (physical 0x0C150000).
@   Flash 0x00700000-0x007FFFFF (the PM is at 0x007F0000): this code maps
@   it as virtual 0x5B000000 itself, one 1 MB section written into the
@   level 1 page table (seen at virtual 0x41000000), then drains the
@   write buffer and flushes the TLBs.
@   Flash 0x02400000-0x029FFFFF (drive C: is 0x02400000-0x027FFFFF): the
@   bootstrap already maps it as virtual 0x59200000.
@   FBUS = UART port 0: set-up as ENOS's FBUS open (flash 0xC4044), bit
@   rate from ENOS's divisor table (flash 0x2E651C) with the clock index
@   as 0xC1604. Entry 10 (230400) is used: at this point the UART runs
@   from 13 MHz, not the 19.2 MHz the table assumes, so it gives about
@   156,800 bit/s (entry 9, 115200, gives about 78,000).
@   Transmit as ENOS 0x1BE10C / 0x1BDFD4: bytes << 8 to +0x554, then
@   count - 1 to +0x55A.
@   UEM watchdog: an 8-bit write of 0x20 to UEM register 0x12 (bus
@   address 0x32) through the serial bus at +0x420. On a phone this
@   does not keep it on: it is switched off 36 s after power-on anyway,
@   so each power-on gives about 260 KB (docs/FLASHING.md 12.3).
@ Pacing: after each FIFO load of up to 8 bytes the code waits DELAY loop
@ turns (no status bit is trusted).
@
@ Output, sent over and over so a receiver can start at any time and a
@ bad block is mended by the next pass:
@   per region: "NGDUMP1R" start(u32 LE) length(u32 LE)
@   per 256-byte block: "NGDB" address(u32 LE) data[256] sum16(LE)
@   (sum16 = sum of the 4 address bytes and the data bytes, mod 65536)
@   after all regions: "NGDUMP1E" pass(u32 LE) 0(u32)
@ The region table (label regions, offset 0x390) holds up to three entries
@ of start, length, virtual address to read, and an entry of zeros.

        .text
        .code 32

        .equ ASIC,      0x58150000
        .equ BLOCK,     256
        .equ DELAY,     20000           @ loop turns after each FIFO load
        .equ RATE,      20              @ 2 * divisor entry (10 = 230400)

_start:
        msr     cpsr_c, #0xD3           @ SVC, IRQ and FIQ off
        @ No stack: every routine is a leaf that keeps to r0-r3, r8, r9, r12.
        ldr     r0, =0x00700C02         @ section: flash 0x00700000, read/write
        ldr     r1, =0x410016C0         @ level 1 entry of virtual 0x5B000000
        str     r0, [r1]
        mov     r0, #0
        mcr     p15, 0, r0, c7, c10, 4  @ drain the write buffer
        mcr     p15, 0, r0, c8, c7, 0   @ flush the TLBs
        bl      kick
        bl      uart_init
        mov     r11, #0                 @ pass number
pass:
        adr     r10, regions
next_region:
        ldr     r4, [r10], #4           @ start (flash address, sent)
        ldr     r5, [r10], #4           @ length
        ldr     r12, [r10], #4          @ virtual address to read
        cmp     r5, #0
        beq     pass_end
        adr     r0, magic_r
        mov     r1, #8
        bl      send
        mov     r0, r4
        bl      send_u32_
        mov     r0, r5
        bl      send_u32_
block:
        bl      kick
        adr     r0, magic_b
        mov     r1, #4
        bl      send
        mov     r0, r4
        bl      send_u32_
        @ checksum: address bytes + data bytes
        and     r6, r4, #0xFF
        add     r6, r6, r4, lsr #24
        mov     r1, r4, lsr #8
        and     r1, r1, #0xFF
        add     r6, r6, r1
        mov     r1, r4, lsr #16
        and     r1, r1, #0xFF
        add     r6, r6, r1
        mov     r7, #0
1:      ldrb    r1, [r12, r7]
        add     r6, r6, r1
        add     r7, r7, #1
        cmp     r7, #BLOCK
        blo     1b
        mov     r0, r12
        mov     r1, #BLOCK
        bl      send
        mov     r0, r6
        bl      send_u16_
        add     r4, r4, #BLOCK
        add     r12, r12, #BLOCK
        subs    r5, r5, #BLOCK
        bhi     block
        b       next_region
pass_end:
        adr     r0, magic_e
        mov     r1, #8
        bl      send
        mov     r0, r11
        bl      send_u32_
        mov     r0, #0
        bl      send_u32_
        add     r11, r11, #1
        b       pass

@ UEM register 0x12 = 0x20, an 8-bit frame (+0x420 frame length - 1,
@ +0x422 address, +0x426 data, bit 10 of +0x422 when done)
kick:
        mov     r0, #0x32
        mov     r1, #7
        mov     r2, #0x20
        ldr     r3, =ASIC + 0x400
        strh    r1, [r3, #0x20]
        strh    r0, [r3, #0x22]
        strh    r2, [r3, #0x26]
        ldr     r1, =100000
1:      ldrh    r0, [r3, #0x22]
        tst     r0, #0x400
        bxne    lr
        subs    r1, r1, #1
        bne     1b
        bx      lr

uart_init:
        ldr     r3, =ASIC
        add     r2, r3, #0x500
        @ ENOS 0x1BDCF0
        mov     r0, #0x18
        strh    r0, [r2, #0x3A]
        ldrh    r0, [r2, #0x3A]
        mov     r0, #6
        strh    r0, [r2, #0x3A]
        ldr     r0, =0x239
        strh    r0, [r2, #0x3C]
        ldr     r0, =0x211
        strh    r0, [r2, #0x3C]
        mov     r0, #0x10
        strh    r0, [r3, #0x4C]
        mov     r0, #0x18
        strh    r0, [r2, #0x6A]
        ldrh    r0, [r2, #0x6A]
        mov     r0, #0x79
        strh    r0, [r2, #0x6C]
        mov     r0, #6
        strh    r0, [r2, #0x6A]
        mov     r0, #0x10
        strh    r0, [r3, #0x4A]
        @ ENOS 0x1BDD40, 0x1BDCDC, 0x1BDD4C, 0x1BE040
        mov     r0, #4
        strh    r0, [r2, #0x3E]
        mov     r0, #4
        strh    r0, [r2, #0x06]
        mov     r0, #3
        strh    r0, [r2, #0x04]
        add     r1, r3, #0x200
        ldrh    r0, [r1]
        bic     r0, r0, #1
        strh    r0, [r1]
        mov     r0, #8
        strh    r0, [r2, #0x60]
        @ bit rate, ENOS 0x1BDE10 and the clock index of 0xC1604
        ldrh    r1, [r3, #0x02]
        ldr     r12, =0x5800428C
        ldrb    r12, [r12]
        mov     r0, #0
        tst     r1, #0x40
        beq     2f
        cmp     r12, #5
        moveq   r0, #5
        movne   r0, #1
        b       3f
2:      tst     r1, #0x20
        movne   r0, #2
        bne     3f
        tst     r1, #0x10
        beq     4f
        cmp     r12, #6
        moveq   r0, #6
        movne   r0, #3
        b       3f
4:      tst     r1, #0x08
        movne   r0, #4
        bne     3f
        ldr     r1, =0x50000176         @ ROM view of flash 0x176
        ldrh    r1, [r1]
        tst     r1, #0x8000
        movne   r0, r12
3:      cmp     r0, #5
        movhi   r0, #0
        mov     r1, #22
        mul     r0, r1, r0
        ldrh    r1, [r3, #0x4A]
        tst     r1, #0x40
        moveq   r1, #RATE               @ ENOS picks by +0x4A bit 6;
        movne   r1, #RATE               @ both use the same entry here
        add     r0, r0, r1
        adr     r1, divisors
        ldrh    r0, [r1, r0]
        strh    r0, [r2, #0x08]
        bx      lr

@ send r1 bytes from r0, 8 at a time; after each FIFO load start the
@ bytes and wait DELAY loop turns
send:
        mov     r9, r0
        mov     r8, r1
        ldr     r2, =ASIC + 0x500
5:      cmp     r8, #0
        bxeq    lr
        cmp     r8, #8
        movhi   r3, #8
        movls   r3, r8
        mov     r1, #0
6:      ldrb    r0, [r9, r1]
        mov     r0, r0, lsl #8
        strh    r0, [r2, #0x54]
        add     r1, r1, #1
        cmp     r1, r3
        blo     6b
        sub     r0, r3, #1
        strh    r0, [r2, #0x5A]
        ldr     r0, =DELAY
7:      subs    r0, r0, #1
        bne     7b
        add     r9, r9, r3
        sub     r8, r8, r3
        b       5b

@ send the low 4 (send_u32_) or 2 (send_u16_) bytes of r0, LSB first
send_u32_:
        mov     r3, #4
        b       8f
send_u16_:
        mov     r3, #2
8:      ldr     r2, =ASIC + 0x500
        mov     r9, r0
        mov     r1, r3
9:      and     r0, r9, #0xFF
        mov     r0, r0, lsl #8
        strh    r0, [r2, #0x54]
        mov     r9, r9, lsr #8
        subs    r1, r1, #1
        bne     9b
        sub     r0, r3, #1
        strh    r0, [r2, #0x5A]
        ldr     r0, =DELAY
7:      subs    r0, r0, #1
        bne     7b
        bx      lr

        .align  2
magic_r: .ascii "NGDUMP1R"
magic_b: .ascii "NGDB"
magic_e: .ascii "NGDUMP1E"
        .align  2
@ ENOS's divisor table (flash 0x2E651C): 6 clock indexes x 11 rates
divisors:
        .hword 0x6a94,0x254a,0x22a5,0x8152,0x40a9,0xa054,0x6038,0x602a,0x401c,0x200e,0x0007
        .hword 0x0fd2,0x07e9,0x83f4,0x41fa,0x20fd,0x807e,0x6054,0x403f,0x402a,0x2015,0x800a
        .hword 0x0dac,0x06d8,0x036c,0x81b5,0xc0da,0x606d,0xe048,0xc036,0x8024,0x4012,0x2009
        .hword 0x0fa0,0x07d0,0x03e8,0x01f4,0x00fa,0x007d,0x6053,0x803e,0xa029,0xe014,0x600a
        .hword 0x0fa0,0x07d0,0x03e8,0x01f4,0x00fa,0x007d,0x6053,0x803e,0xa029,0xe014,0x600a
        .hword 0x0d2f,0x8697,0xc34b,0x01a4,0x00d3,0x8069,0x4046,0xc034,0x2023,0x8011,0xc008
        .align  2
@ start, length, virtual address; ngdump.py rewrites these
regions:
        .word 0x00770000, 0x00090000, 0x5B070000
        .word 0x027F0000, 0x00010000, 0x595F0000
        .word 0x02400000, 0x003F0000, 0x59200000
        .word 0, 0, 0
        .ltorg
