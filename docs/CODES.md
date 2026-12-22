# Keypad codes

The codes a NEM-4 acts on when they are typed on the home screen, read from
its firmware and tried in the emulator. No code was entered on a real phone
for this page.

Marks: [ROM] read from the V4.03 firmware (`nem440.3c1`); [EMU] entered in
ngage-emu running V4.03, on a copy of the flash; [WEB] only claimed on web
pages. V3.30 (`nem433.0c1`) holds the same set of code strings; its handlers
were not compared.

WARNING: `*#7370#` erases everything on C:. `*#7780#` resets the settings.
Three wrong PINs block the SIM, and ten wrong PUKs destroy it for good.

## Phone codes

These act on the last key, without Send.

| Code | What it does | Checked | In the emulator |
|---|---|---|---|
| `*#06#` | Shows the IMEI ("Serial no.") | [ROM] [EMU] | Works; shows the emulated phone's IMEI |
| `*#0000#` | Shows firmware version, date and type | [ROM] [EMU] | Works: "V 4.03, 26-11-2003, NEM-4" |
| `*#2820#` | Shows the Bluetooth device address | [ROM] [EMU] | Works, but with Bluetooth off it showed 0000e0000001, not an address starting 006057 as the emulator gives the module by default |
| `*#7780#` | Restores the original settings, then restarts | [ROM] [EMU] | Runs and restarts the phone |
| `*#7370#` | Formats C:, then restarts | [ROM] [EMU] | Runs and restarts the phone |

Both resets ask the same question, "Restore all original device settings?
Device will restart.", so the prompt does not say that `*#7370#` also
deletes the user's data. After Yes they ask for the lock code (12345 unless
it was changed). After the restart the
emulated phone asks for the time. What was left on C: was not compared file by
file.

What each reset does is a script on drive Z: [ROM]:

- `*#7780#` runs `Z:\System\rfs\script0.txt`. It deletes named settings files
  (calendar, clock, unit converter, voice recorder, RealPlayer and others)
  and `C:\System\bootdata\LocaleData.D??`, puts back the profiles database,
  and resets lists of shared settings, among them the wallpaper, screen
  saver, call settings and volumes. It names no contacts, messages, pictures
  or installed applications.
- `*#7370#` runs `Z:\System\rfs\script1.txt`, which is `FORMAT C:`. The
  memory card (E:) is not named. `ScriptInit.txt` holds the commands that
  copy the supplied pictures and create the standard folders on C:.

Each script ends with a `SPEC` line, special steps that were not traced.

## SIM codes

These also act on the last `#`, without Send. In these codes `old`, `new`
and so on stand for digits.

| Code | What it does | Checked |
|---|---|---|
| `**04*old*new*new#` | Changes the PIN | [ROM] [EMU] |
| `**042*old*new*new#` | Changes PIN2 | [ROM] [EMU] |
| `**05*PUK*new*new#` | Unblocks the PIN | [ROM] [EMU] |
| `**052*PUK2*new*new#` | Unblocks PIN2 | [ROM] |

In the emulator `**04*...#` is recognised, but the phone answers "Set PIN
code request to on", since the PIN request is off. The simulated SIM accepts
any PIN command without checking the digits. For `**05*` and
`**042*` only the code being taken off the screen was seen, no result message.
`**052*` was not entered.

Typing `**`: a second quick press of `*` turns it into `+`. Wait about a
second between the two presses.

## Less known codes

None of these is in the web lists read for the N-Gage (see Web sources). No
secret `*#...#` code was found beyond the table above.

| Code | What it does | Checked |
|---|---|---|
| `#pw+code+n#` | Takes off a SIM lock (the lock that ties the phone to an operator) | [ROM] [EMU] |
| `*pw+code+n#` | Puts a SIM lock on | [ROM] [EMU] |
| `n#`, one to three digits | Fetches the number stored at place n on the SIM | [ROM] |
| `0`, `1`, `2`, `3`, `4`, `1x`, `2x`, then Send | Controls the calls in progress | [ROM] |

WARNING: do not try the `pw` codes on a real phone. A list for other Nokia
phones calls `#pw+1234567890+1#` a harmless way to show the lock status [WEB],
but this firmware passes it on as an attempt to unlock [ROM]. Phones usually
allow only a few wrong attempts; the limit on a NEM-4 was not looked up.

- `p`, `w` and `+` are typed with quick presses of `*`: two for `+`, three for
  `p`, four for `w`. `code` and `n` are digits; `n` presumably picks which
  lock. The code acts on the last `#`, without Send. In the emulator both
  forms, with the made-up code 1234567890 and 1, answer "Not allowed" [EMU].
- `1#`, `5#` and `250#` only stayed on the screen in the emulator. What the
  simulated SIM has stored there was not checked, so the fetch was not seen
  working.
- The call digits have these meanings in 3GPP TS 22.030 (from general
  knowledge, not read from the ROM): 0 ends held calls or refuses a waiting
  one, 1 ends the active call and takes the other, 2 holds the active call and
  takes the other, 3 joins the calls, 4 connects the two callers and leaves;
  `1x` ends call x, `2x` holds all but call x. The parser accepts them, but
  what `Phone.app` does with them was not traced. They could not be tried,
  since calls in the emulator did not get past "Calling".

One leftover does nothing: `Phone.app` has a handler that hands a number to
`SetDebugAreaL` in `PhoneEngine.dll`. No code that starts it was found, and
that function is empty in this firmware [ROM].

## Network service codes

These need Send. The phone turns them into requests to the network, so the
operator decides what they do. The table is in `PhoneParser.dll` [ROM]; the
names are those of 3GPP TS 22.030.

The start of the code picks the action: `*` activate, `#` deactivate, `*#`
query, `**` register, `##` erase. A `*` code that carries a number registers
it, so `*21*number#` works like `**21*number#`.

| Service code | Service | Accepted forms |
|---|---|---|
| 21 | Divert all calls | `*21#` `#21#` `*#21#` `**21*number#` `##21#` |
| 61 | Divert if not answered | as 21, and `**61*number**seconds#` |
| 62 | Divert if out of reach | as 21 |
| 67 | Divert if busy | as 21 |
| 002 | All diverts | as 61, but no query |
| 004 | All conditional diverts | as 61, but no query |
| 33 | Bar outgoing calls | `*33*password#` `#33*password#` `*#33#` |
| 331 | Bar outgoing international calls | as 33 |
| 332 | Bar international calls except to the home country | as 33 |
| 35 | Bar incoming calls | as 33 |
| 351 | Bar incoming calls when roaming | as 33 |
| 330 | All barring | `#330*password#` only |
| 333 | All outgoing barring | `#333*password#` only |
| 353 | All incoming barring | `#353*password#` only |
| 03 | Change the barring password | `**03*330*old*new*new#`, also with `*03` |
| 43 | Call waiting | `*43#` `#43#` `*#43#` |
| 30 | Caller's number shown (CLIP) | `*#30#` only |
| 31 | Own number hidden (CLIR) | `*#31#` only |
| 76 | Connected number shown (COLP) | `*#76#` only |
| 77 | Connected number hidden (COLR) | `*#77#` only |
| 300 | Caller's name shown (CNAP) | `*#300#` only |

Diverts, barring and call waiting can be limited to one kind of call by a
service group after the number or password: 11 is voice, 13 fax. For example
`**21*number*11#`, `*33*password*11#` or `*43*11#`.

Before a phone number, for one call: `#31#number` hides the own number and
`*31#number` shows it. The firmware reads both prefixes [ROM]; which one hides
is from TS 22.030.

Any other code that ends in `#` goes to the network as a USSD request when
Send is pressed, for example an operator's balance code such as `*100#`.

In the emulator the codes are recognised and "Requesting" appears, but the
simulated cell does not answer them. `*#21#` ended in "Request not
completed" [EMU]. Also entered, as far as "Requesting": `*#30#`, `*#31#`,
`*#33#`, `*#43#`, `*#76#` and `*#100#`. The rest of the table is [ROM] only.

## Codes from the web that a NEM-4 does not have

These appear in lists for Nokia or Series 60 phones, but their digits are
nowhere in the V4.03 firmware as text.

| Code | Claimed use [WEB] | On a NEM-4 |
|---|---|---|
| `*#92702689#` | Life timer | Nothing when typed; with Send it goes to the network as USSD [EMU] |
| `*#7370925538#` | Resets the Wallet | No such code [ROM] |
| `*#62209526#` | WLAN address | No such code [ROM]; the phone has no WLAN |
| `*3370#`, `#3370#` | Enhanced Full Rate speech on and off | No such code [ROM] |

Lists also give a key combination for formatting C: at power-on: hold Call,
`*` and `3` while switching on [WEB]. In the emulator, holding them from
power-on formatted nothing: the flash changed as little as in a start with no
key held (13 blocks of 4 KB, against 180 after `*#7370#`) [EMU]. No check for
these keys was found in the start-up programs, though they were not read in
full. That fits what the project owner reports: the combination works only on
the N-Gage QD, and only with firmware 4.60. That firmware was not looked at
for this page. Holding Edit, Edit and C, or `3`, `*` and
Menu formatted nothing either.

One list made for the N-Gage describes `*330*`, `*333*` and `*353*` as
switching barring on. In this firmware those three can only be switched off
[ROM].

## Where this is in the firmware

- `PhoneParser.dll`: the phone and SIM codes are added at 0x35F0 (file
  offsets here and below), each with a number; `*#06#` is checked separately
  at 0xCC8. The network table is built at 0x25B4. An entry such as
  "21  2 2 2 4 2" is the service code, then the form accepted for activate,
  deactivate, query, register and erase; 0 means not accepted.
- `Phone.app` 0x157F8 acts on the number: 0 `*#0000#`, 1 to 4 the SIM codes,
  5 `*#7780#`, 6 `*#7370#`, 8 `*#2820#`. Number 7 has no code and its handler
  does nothing.
- `PhoneParser.dll` 0x1260 reads `*pw+` and 0x1300 `#pw+`; they end in
  `LockSimL` and `UnlockSimL` of `SecUi.dll`, called from `phonecntfinder.dll`
  0xDF8. `n#` is read at 0x19B4 and handled in `Phone.app` 0x1D858. The call
  digits are read at 0x1D74. The empty debug function is reached from
  `Phone.app` 0x158DC.
- `phonecntfinder.dll` 0xEF8 starts the reset through `Rfs.dll`: 0 is
  `script0.txt`, 1 is `script1.txt`.

`fwtool.py extract` (see `tools/ngflash/README.md`) unpacks these files.

## Web sources

- https://mobilespecs.net/phone/codes/Nokia/Nokia_N-Gage.html
- https://filesaveas.com/series60faq.html
- https://filesaveas.com/7650.html
- https://symbianism.blogspot.com/2008/08/nokia-codes.html
- https://sgcom.squarespace.com/blog/2008/08/06/star-hash-codes
- https://www.scribd.com/doc/37038547/Nokia-Codes (seen only as a search
  result; the `#pw+` codes, not for the N-Gage)
