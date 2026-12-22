# Pulse 0.2 (N-Gage overclocker): what the emulator must reproduce

Analysis of `Pulse0.2.sis` (2005, "hwtricks (c) 2005 by zg"). Notes only;
no Pulse code is part of the emulator.

## Package

| File | Role |
| --- | --- |
| `system\apps\Pulse\Pulse.app` | UI |
| `system\apps\Pulse\hwtricks.dll` | user side; imports PHONET, ISIMSG, PNMSG, HAL |
| `system\libs\pl01.dll` | **kernel side**: imports EKERN.EXE ordinals 83, 165, 303, 332, 401, 402, 416, 419, 447, 469, 470, 488, 497 |
| `system\libs\pld01.ldd` | 76-byte stub logical device driver that jumps through a pointer: the way into supervisor mode |
| `system\recogs\PulseD.mdl` | recognizer, loaded at every boot, re-applies the setting |

## How it overclocks

`pl01.dll` carries a table of 16 presets (48 bytes each, at code offset
`0xAA8`). Each preset holds a 16-bit clock-control value, the resulting CPU
frequency in kHz, two scaling ratios, and two memory-controller settings:

| Clock value | CPU kHz | Memory setting |
| --- | --- | --- |
| (stock) | 104000 | |
| 0x2970 | 117000 | |
| 0x2750 | 121333 | |
| 0x29F0 | 123500 | |
| 0x2A70 | 130000 | 0x08018000 |
| 0x2AF0 | 136500 | 0x08018000 |
| 0x2B70 | 143000 | 0x08020000 |
| 0x28D0 | 147333 | 0x08020000 |
| 0x2BF0 | 149500 | 0x08020000 |
| 0x2C70 | 156000 | 0x08020000 |

The values fit this DPLL calculation from the 26 MHz VCXO reference:
`f = 26 MHz x M / D`, with `M = (value >> 7) & 0x1F` and
`D = ((value >> 5) & 3) + 1`. For example, 0x2970 has M 18 and D 4,
giving 117 MHz; 0x28D0 has M 17 and D 3, giving 147.33 MHz. This decoding
fits all nine presets but is inferred from the values, not documented. The
value is passed, together with the identifier `0x00149000`,
to an imported kernel function; the memory settings go with identifiers
`0x00120014` / `0x00120018`. Pulse also swaps a kernel data pointer at
`0x800004AC` for its own handler while a preset is active, and scans kernel
data `0x80400000-0x8041FFF8` for a timing structure (period 15625 us, 8, 16).

## Consequences for the emulator

1. Pulse never touches hardware directly: it calls the ROM's own kernel and
   variant functions. Because the emulator runs the real ROM, those calls
   execute unchanged. The emulator only has to implement the clock-control
   and memory-controller registers they write.
2. The CPU clock comes from the guest-programmed MCU DPLL register, not a
   constant. The emulator derives its rate from the 26 MHz reference and the
   documented multiplier/divider fields. At a DPLL transition it accounts for
   elapsed cycles using the old rate and preserves fractional timer/frame
   phase. Timer input rates remain fixed in the current model; whether the
   timer hardware itself changes rate under Pulse overclocking is not yet
   established on a real phone.
3. Memory wait states must come from the memory-controller registers, so a
   preset that changes them changes memory timing.
4. Pulse's path into supervisor mode (loading `pld01.ldd`, which jumps
   through a pointer it patched) must behave as on the device, which it will
   when the real loader and kernel run.

Next step: run Pulse on a real phone at stock and overclocked settings, then
measure the timer 0 and timer 1 periods before and after each transition.
This will establish whether their input clocks track the MCU DPLL or whether
Pulse rescales timer counts to preserve their wall-clock periods.

## Kernel functions Pulse calls

Pulse's EKERN imports resolve to these kernel functions:

| Ordinal | Function |
| --- | --- |
| 83, 332 | `ImpHal::DisableIrqsToLevel2`, `ImpHal::RestoreIrqs` |
| 401, 402 | `TNgage::SetRegister16`, `TNgage::SetRegister32` (write a register at 0x58000000 + offset) |
| 416, 447 | `TNgage::SetTimerCounter`, `TNgage::TimerCounter` |
| 419 | `TNgage::SetTimerPostScaler` |
| 469 | `Arch::Variant` |
| 470 | `Plat::WaitAtLeastAMicroSecond` |
| 165, 303, 488, 497 | `DLogicalDevice` members (it is a logical device driver) |

So Pulse's register numbers 0x00120014 and 0x00120018 are offsets in the
peripheral window: physical 0x0C120014 / 0x0C120018. They are one clock
control register: 1s written to the first set bits, 1s written to the second
clear them (see ACCURACY.md, "Clock register pair"). The presets' values
differ in bits 15-19, 3 or 4: probably the divider of the flash clock, which
is 104 / 3 MHz at stock speed. The memory card's clock is in bits 7-10 of the
same register, which these values leave alone. With interrupts held off, Pulse rewrites them and
then rescales the ASIC timers (counter and post-scaler), so that system
time keeps running at the right rate at the new clock. This is ROM behaviour
consistent with timer inputs changing or with software intentionally
preserving wall-clock periods; it does not by itself establish the physical
timer clock source. The emulator should first derive the CPU and timer phases
from the clock transition and leave timer-input verification to real-hardware
measurement.
