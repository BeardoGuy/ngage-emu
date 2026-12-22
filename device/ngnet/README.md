# ngnet

Opens Internet connections with the phone's own GPRS software, to try the
emulator's simulated network and its gateway to the host's
(`docs/USAGE.md`, Network).

## How it works

`ngnet.exe` makes a GPRS access point named "Emulator" (access point name
"internet") unless there is one, makes it the one used without asking, and
connects. Then it does what `E:\ngnet.txt` says, one command a line:

```text
dns HOST            look a name up
tcp HOST PORT TEXT  connect, send TEXT (\r and \n as such), show the answer
udp HOST PORT TEXT  send a datagram, show the answer
keep SECONDS        keep the connection open
setup               (alone) only make the access point
```

It logs to the debug port, which `ngage-emu run` shows as
`[guest] ngnet: ...`.

## Build and run

With the ngage-toolchain (see `CMakePresets.json`):

```text
cmake --preset ngage-release
cmake --build out/build/ngage-release
ngage-emu run --network on --app out/build/ngage-release/ngnet.exe FOLDER
```

FOLDER holds `ngnet.txt`, for example:

```text
dns example.com
tcp example.com 80 GET / HTTP/1.0\r\nHost: example.com\r\n\r\n
```

It changes the phone's communication settings. It is meant for the
emulator and has not been tried on a real phone.
