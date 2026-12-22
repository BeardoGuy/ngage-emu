# ngbox: an open stand-in for the Twister box on a Raspberry Pi Pico

Status: DESIGN, NOT WORKING YET. The PC side is complete and tested; the
phone side is a best guess until one recording of the Twister's wires has
been made (see "Capture plan" below). Do not connect it to a phone you
need before then.

## 1. What the Twister does, and what ngbox has to do

ngflash (tools/ngflash) already does all the flashing work: loader,
flash algorithm, FAID, erase, programming, P_Data. Those run on the phone.
The Twister only does three things:

1. Power: it supplies the phone through the battery contacts (there is
   no battery while flashing) and holds BSI with the service-mode
   resistor.
2. Wake-up: for the box command 62 FF 02 93 it makes the phone's boot
   ROM answer with its chip ID (92 00 82). How it does that on the wires
   is NOT KNOWN.
3. Pass bytes: it relays what ngflash sends (74 ...), reads the phone's
   answers (77 ...), programs blocks (7D ...), and adds a status byte and
   72 to each answer.

ngbox speaks the same box commands over a USB serial port, so ngflash
only needs `--backend pico`. The command parser (pico/src/box.c) is
tested on the PC with the exact byte sequences ngflash sends
(pico/test/test_box.c). The phone side (pico/src/link_pico.c) keeps every
guessed value in one table, ngbox_cfg, and the wake-up in one function,
l_boot_hello; the capture fills them in.

## 2. Reference: the NEM-4 flash cable (from the Dct4_UFS schematic, 2003)

The box's RJ45 plug to the phone. Phone pads are under the battery.

    RJ45 pin | box signal | goes to
    ---------+------------+------------------------------------------
       1     | Vpp        | test pad VPP
       2     | GND        | battery GND and test pad GND
       3     | MBUS       | test pad MBUS
       4     | TxD (box)  | test pad RxD (phone receives)
       5     | RxD (box)  | test pad TxD (phone sends)
       6     | IBI        | 3.3K resistor, then BSI (battery contact)
       7     | P3v        | not connected
       8     | P5v        | battery contact Vbat
             |            | BSI - 68K resistor - GND (in the cable)

The 68K from BSI to ground is the resistor that puts the phone into
service (local) mode: the phone reads BSI at power-on and, with this
value, starts without the user interface, as on the box. IBI pulsed high
through the 3.3K onto BSI is what switches the phone on.

Both resistors are in the cable. If you use the original cable, do not
add them again.

## 3. Simplest build: the original cable on a Pico

Keep the NEM-4 cable and replace only the box. An RJ45 breakout board
(8 screw terminals) takes the cable's plug.

### Parts

    qty | part                                   | note
    ----+----------------------------------------+-------------------------
     1  | Raspberry Pi Pico (RP2040)             | any Pico or Pico 2
     1  | RJ45 breakout, 8 terminals             | for the NEM-4 cable
     1  | adjustable LDO with enable pin, 1 A+,  | for example MCP1826S-ADJ
        | dropout under 0.5 V                    | or a ready-made module
     2  | resistors for the LDO's output divider | set it to 3.9 V
     1  | 10 uF + 10 uF ceramic capacitors       | LDO in and out
     1  | polyfuse 750 mA (or 500 mA)            | in the 5 V line
     2  | 100K resistors                         | Vbat sense divider
     1  | 1K resistor, 1 4.7K resistor           | TxD level divider
     1  | 100 ohm resistor                       | MBUS series resistor
     1  | LED + 330 ohm (optional)               | the Pico's own LED works

### Pico pins

    Pico pin   | GPIO | function          | to
    -----------+------+-------------------+--------------------------------
    1          | GP0  | UART0 TX (FBUS)   | 1K, then RJ45 pin 4 (box TxD);
               |      |                   | 4.7K from pin 4 to GND
    2          | GP1  | UART0 RX (FBUS)   | RJ45 pin 5 (box RxD), direct
    4          | GP2  | MBUS, open drain  | 100 ohm, then RJ45 pin 3
    5          | GP3  | IBI               | RJ45 pin 6 (the cable has the
               |      |                   | 3.3K); driven high for a pulse,
               |      |                   | otherwise an input
    6          | GP4  | VBAT_EN           | LDO enable pin
    7          | GP5  | VPP (unused)      | not connected, see below
    31         | GP26 | ADC0, Vbat sense  | middle of 100K/100K from Vbat
               |      |                   | to GND
    3, 8, 38   | GND  | ground            | RJ45 pin 2, LDO ground
    40         | VBUS | USB 5 V           | polyfuse, then LDO input
    -          | GP25 | LED               | on while the phone is powered

RJ45 pin 8 (P5v, the phone's Vbat) goes to the LDO output. Pin 7 stays
free. Pin 1 (VPP) stays free for now.

### Voltage levels

- The phone's FBUS and MBUS run at about 2.7-2.8 V (UNVERIFIED: measure
  it). The Pico runs at 3.3 V.
- Pico to phone (GP0 to phone RxD): the 1K / 4.7K divider gives
  3.3 V * 4.7 / 5.7 = 2.72 V.
- Phone to Pico (phone TxD to GP1): direct. A 2.7 V high is above the
  Pico's 2.0 V input threshold.
- MBUS: the phone has the pull-up. The Pico only ever pulls it low or
  lets go (input), so it never drives 3.3 V onto it.
- IBI: GP3 high gives 3.3 V through the cable's 3.3K onto BSI, which
  the cable's 68K holds to ground: about 3.15 V on BSI during the pulse.
  The Twister's IBI level is UNVERIFIED. If the capture shows a lower
  level, add a divider or a diode.
- VPP: the NEM-4's AMD flash chips need no programming voltage, and
  ngflash has flashed phones without anyone knowing whether the box
  drives VPP. Leave it unconnected until the capture shows otherwise.

### Power for the phone

There is no battery while flashing: ngbox supplies the phone through the
battery contacts, as the box's P5v line does.

- The LDO makes about 3.9 V from USB 5 V (the Twister's level is
  UNVERIFIED: measure it during the capture and set the LDO to match,
  within 3.7-4.2 V).
- GP4 switches the LDO's enable pin: the phone is off until ngflash
  asks for it (box command 67).
- GP26 reads Vbat through the 100K/100K divider (the firmware has
  ngbox_link_vbat_mv for it).
- Current: the phone draws its peak at power-on and while erasing. A USB
  2.0 port gives 500 mA. With a good port or a powered hub that should
  do for flashing (UNVERIFIED: measure the current during the capture).
- Use an external supply if the phone resets during erase, or if the
  port is a weak one (front panel, unpowered hub, laptop on battery):
  either a 5 V / 2 A supply into the LDO input instead of VBUS (keep the
  grounds together), or a lab supply at 3.9 V with a 1 A current limit
  wired straight to RJ45 pin 8, with GP4 left unused.
- The polyfuse protects the PC's port. Set a lab supply's current limit
  to about 1 A.
- Never connect a battery to the phone while it is on ngbox.

## 4. Firmware

pico/ holds the firmware (C, Pico SDK, TinyUSB):

    src/box.c          box command parser (no SDK; tested on the PC)
    src/box.h          the commands and the phone-link interface
    src/link_pico.c    pins, power, IBI, FBUS UART; GUESSED values in
                       ngbox_cfg, wake-up in l_boot_hello
    src/main.c         USB serial port; DTR ends pass-through, the baud
                       rate sets FBUS in pass-through
    src/usb_descriptors.c, src/tusb_config.h   USB set-up
    test/test_box.c    host test of the parser

Build (needs the Pico SDK and PICO_SDK_PATH):

    cmake -S tools/ngflash/pico -B out/pico -G Ninja -DPICO_BOARD=pico
    cmake --build out/pico

Hold BOOTSEL while plugging the Pico in and copy out/pico/ngbox.uf2 to
the drive that appears. Without the Pico SDK, the same CMakeLists builds
the host test:

    cmake -S tools/ngflash/pico -B out/pico-host
    cmake --build out/pico-host
    out/pico-host/ngbox-test

Then:

    py ngflash.py probe --backend pico

The commands ngbox answers, as ngflash uses them:

    PC sends            | ngbox answers | does
    --------------------+---------------+-----------------------------------
    56                  | 32 bytes text | its version ("ngbox-pico ...")
    3F                  | 4E 47 ("NG")  | hello
    78                  | 3E            | session start
    32, 58, A5          | 72, 5A, C3    | as the box does
    42 nn               | nothing       | line speed (kept, not used)
    67                  | 72            | phone supply on, IBI pulse
    68 nn               | 72            | line control (taken as MBUS) [HYP]
    62 FF 02 93         | 92 hi lo 72   | boot ROM wake-up [HYP]; 03 00 00 72
                        |               | when the phone does not answer
    74 ff u24 data      | status 72     | bytes to the phone
    77 FF 40 00 00 00   | status 72     | status byte
    77 sel reg u24      | data status 72| bytes from the phone
    7D ... block ... 5A | status 72     | program one 0x14 block (bit 0x80
                        |               | set: taken)
    66                  | nothing       | then A5 gives C3 and the line is
                        |               | the phone's FBUS until DTR drops

ngbox does not imitate the Twister's own identification or its
authentication (commands 44, 4C and others): ngflash asks an ngbox for
its version (56) instead.

## 5. Capture plan: the one recording that fills in the unknowns

What is needed: a USB logic analyser with at least 8 channels and 24 MHz
(the common FX2-based ones, with sigrok PulseView, free), a multimeter,
and an RJ45 breakout or a cut-open patch lead between the Twister and
the cable, so the analyser can clip onto the 8 lines while the box and
the phone work normally.

### Channels

    channel | RJ45 pin | line      | why
    --------+----------+-----------+-------------------------------------
    D0      | 4        | box TxD   | what the box sends to the phone
    D1      | 5        | box RxD   | what the phone answers
    D2      | 3        | MBUS      | held low at power-on? used at all?
    D3      | 6        | IBI       | pulse length and timing
    D4      | 1        | VPP       | driven at all?
    D5      | 8        | P5v/Vbat  | when the supply switches (logic only)
    GND     | 2        | GND       | the analyser's ground

Sample at 24 MHz (enough for up to about 3 Mbaud on FBUS). The FX2
analysers switch at about 1.4 V, which suits the 2.7 V lines.

### Measure with the multimeter (all UNVERIFIED so far)

- RJ45 pin 8 (Vbat) with the phone on, during the probe and during
  erase: the voltage to set the LDO to.
- The current into pin 8 during erase (multimeter in series, or the lab
  supply's display if one is used): whether USB power is enough.
- RJ45 pin 6 (IBI) during the pulse, and BSI at the battery contact:
  the IBI level.
- The FBUS high level on pins 4 and 5: the phone's I/O voltage.

### Steps (nothing here writes to the phone)

1. Phone on the Twister as usual, UFS closed.
2. Start the capture (a few seconds of pre-trigger, or just record 60 s).
3. `py ngflash.py probe` (writes nothing). Save the capture.
4. Again with `py ngflash.py msid` (writes nothing). Save the capture.
5. Optionally `py ngflash.py diag` for the pass-through after box
   command 66 (writes nothing).
6. Keep the ngflash logs of each run: their timestamps line up the USB
   commands with the wire.

### What to read out of it

- Power-on order: Vbat, IBI, MBUS, and the times between them (fills
  off_ms, settle_ms, ibi_ms, hello_wait_ms, mbus_low_at_boot).
- The wake-up: what goes out on D0 after the box gets 62 FF 02 93, at
  which baud rate, and what comes back on D1 (fills boot_baud and the
  function l_boot_hello).
- How the bytes of 74 (loader, algorithm, messages) appear on D0, and
  whether the box adds framing.
- What the box does for 77 FF 80, 77 00 FF and the status byte: which
  line or which phone bytes the status follows (C3, E3, A3, 83).
- How a 7D block goes out, and the baud rate while flashing.
- Whether 68 00 / 68 01 change MBUS or another line.

Then the numbers go into ngbox_cfg and the wake-up into l_boot_hello,
the PC test stays as it is, and the first real test is `ngflash probe
--backend pico`, which writes nothing.
