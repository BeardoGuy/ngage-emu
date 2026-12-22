"""Talk to a SarasSoft UFS3 / Twister box through its FTDI chip.

Everything here comes from one USB capture of UFS DCTxBB5 2.0.3
(see ../UFS-FLASHING-FINDINGS.md, section 8). Meanings marked HYP are
guesses from that capture.

Transports:
- PyFtdiBox: WinUSB (installed for the box with Zadig) through pyftdi and
  libusb. Needs nothing from UFS. Any Python 3 (64-bit is fine).
- PicoSerial: ngbox, the open stand-in on a Raspberry Pi Pico (pico/,
  docs/PICO-BOX.md), as a USB serial port. Needs pyserial.
- Ftdi: an FTDI D2XX DLL. With 64-bit Python use ftd2xx.dll from the FTDI
  driver that UFS installed (no driver change). With 32-bit Python the box's
  own UFS2XX.dll also works (it exports the same D2XX functions).
"""

import ctypes
import sys
import time

FT_FLOW_NONE = 0x0000
FT_FLOW_DTR_DSR = 0x0200


class BoxError(Exception):
    pass


class Ftdi:
    def __init__(self, dll_path):
        self.d = ctypes.WinDLL(dll_path)
        self.h = ctypes.c_void_p()

    def _ok(self, st, what):
        if st != 0:
            raise BoxError("%s failed, FT status %d" % (what, st))

    def open(self, index=0):
        n = ctypes.c_ulong()
        self._ok(self.d.FT_CreateDeviceInfoList(ctypes.byref(n)), "FT_CreateDeviceInfoList")
        if n.value == 0:
            raise BoxError("no FTDI device found (is UFS closed and the box plugged in?)")
        # Open the box by its USB product string, so other FTDI devices on
        # the PC are never touched. FT_OPEN_BY_DESCRIPTION = 2.
        st = self.d.FT_OpenEx(ctypes.c_char_p(b"UFS3 SarasSoft"), 2, ctypes.byref(self.h))
        if st != 0:
            raise BoxError("no device named 'UFS3 SarasSoft' (FT status %d, %d FTDI devices seen)" % (st, n.value))

    def close(self):
        if self.h:
            self.d.FT_Close(self.h)
            self.h = ctypes.c_void_p()

    def reset(self):
        self._ok(self.d.FT_ResetDevice(self.h), "FT_ResetDevice")
        self._ok(self.d.FT_Purge(self.h, 3), "FT_Purge")

    def baud(self, rate):
        self._ok(self.d.FT_SetBaudRate(self.h, ctypes.c_ulong(rate)), "FT_SetBaudRate")

    def data_8n1(self):
        self._ok(self.d.FT_SetDataCharacteristics(self.h, 8, 0, 0), "FT_SetDataCharacteristics")

    def flow(self, mode):
        self._ok(self.d.FT_SetFlowControl(self.h, ctypes.c_ushort(mode), 0x11, 0x13), "FT_SetFlowControl")

    def latency(self, ms):
        self._ok(self.d.FT_SetLatencyTimer(self.h, ctypes.c_ubyte(ms)), "FT_SetLatencyTimer")

    def timeouts(self, rd_ms, wr_ms):
        self._ok(self.d.FT_SetTimeouts(self.h, rd_ms, wr_ms), "FT_SetTimeouts")

    def dtr(self, on):
        self._ok((self.d.FT_SetDtr if on else self.d.FT_ClrDtr)(self.h), "FT_Set/ClrDtr")

    def rts(self, on):
        self._ok((self.d.FT_SetRts if on else self.d.FT_ClrRts)(self.h), "FT_Set/ClrRts")

    def write(self, data):
        n = ctypes.c_ulong()
        buf = ctypes.create_string_buffer(bytes(data), len(data))
        self._ok(self.d.FT_Write(self.h, buf, len(data), ctypes.byref(n)), "FT_Write")
        if n.value != len(data):
            raise BoxError("short write %d of %d" % (n.value, len(data)))

    def read(self, count, timeout_s):
        out = b""
        end = time.time() + timeout_s
        while len(out) < count and time.time() < end:
            q = ctypes.c_ulong()
            self._ok(self.d.FT_GetQueueStatus(self.h, ctypes.byref(q)), "FT_GetQueueStatus")
            if q.value:
                want = min(q.value, count - len(out))
                buf = ctypes.create_string_buffer(want)
                n = ctypes.c_ulong()
                self._ok(self.d.FT_Read(self.h, buf, want, ctypes.byref(n)), "FT_Read")
                out += buf.raw[: n.value]
            else:
                time.sleep(0.001)
        return out


UFS_VID = 0x0888
UFS_PID = 0x5508


class PyFtdiBox:
    """Same interface as Ftdi, over WinUSB / libusb with pyftdi."""

    def __init__(self):
        import os

        try:
            import libusb_package  # ships libusb-1.0.dll for Windows

            os.environ["PATH"] = os.path.dirname(libusb_package.get_library_path()) + os.pathsep + os.environ["PATH"]
        except ImportError:
            pass
        from pyftdi.ftdi import Ftdi as _PyFtdi

        try:
            _PyFtdi.add_custom_vendor(UFS_VID, "sarassoft")
        except ValueError:
            pass
        try:
            _PyFtdi.add_custom_product(UFS_VID, UFS_PID, "ufs")
        except ValueError:
            pass
        self.f = _PyFtdi()
        self.rd_timeout = 1.0

    def open(self, index=0):
        try:
            self.f.open(UFS_VID, UFS_PID, index=index)
        except Exception as e:
            raise BoxError("cannot open the box (VID 0888, PID 5508) with WinUSB: %s" % e)

    def close(self):
        try:
            self.f.close()
        except Exception:
            pass

    def reset(self):
        self.f.reset()
        self.f.purge_buffers()

    # The box's chip reports bcdDevice 0x0200 (FT232AM/BM family). Send the
    # exact divisors UFS used rather than letting pyftdi compute them.
    DIVISORS = {9600: 0x4138, 115200: 0x001A, 2000000: 0x0001}

    def baud(self, rate):
        if rate not in self.DIVISORS:
            raise BoxError("no known divisor for %d baud" % rate)
        self.f.usb_dev.ctrl_transfer(0x40, 0x03, self.DIVISORS[rate], 0, b"", 1000)

    def data_8n1(self):
        self.f.set_line_property(8, 1, "N")

    def flow(self, mode):
        # SIO_SET_FLOW_CTRL: the mode goes in the high byte of wIndex.
        self.f.usb_dev.ctrl_transfer(0x40, 0x02, 0, mode, b"", 1000)

    def latency(self, ms):
        self.f.set_latency_timer(ms)

    def timeouts(self, rd_ms, wr_ms):
        self.rd_timeout = rd_ms / 1000.0

    def dtr(self, on):
        self.f.set_dtr(on)

    def rts(self, on):
        self.f.set_rts(on)

    def write(self, data):
        n = self.f.write_data(bytes(data))
        if n != len(data):
            raise BoxError("short write %d of %d" % (n, len(data)))

    def read(self, count, timeout_s):
        out = b""
        end = time.time() + timeout_s
        while len(out) < count and time.time() < end:
            chunk = bytes(self.f.read_data_bytes(count - len(out), attempt=1))
            if chunk:
                out += chunk
            else:
                time.sleep(0.001)
        return out


NGBOX_VID = 0x2E8A
NGBOX_PID = 0x000A


class PicoSerial:
    """Same interface as Ftdi, for ngbox on a Raspberry Pi Pico. The
    serial line's settings reach the Pico as USB requests: DTR ends its
    FBUS pass-through and the baud rate sets the FBUS rate there; flow
    control and latency mean nothing to it."""

    native = True  # ngbox, not a Twister: UfsBox.identify skips UFS's script

    def __init__(self, port=None):
        import serial  # pyserial

        self.serial = serial
        self.port = port
        self.s = None

    def open(self, index=0):
        from serial.tools import list_ports

        port = self.port
        if not port:
            found = [p.device for p in list_ports.comports()
                     if p.vid == NGBOX_VID and p.pid == NGBOX_PID and (p.product or "").startswith("ngbox")]
            if len(found) <= index:
                raise BoxError("no ngbox (Raspberry Pi Pico, VID 2E8A, PID 000A, product \"ngbox\") found")
            port = found[index]
        try:
            self.s = self.serial.Serial(port, 115200, timeout=0)
        except self.serial.SerialException as e:
            raise BoxError("cannot open %s: %s" % (port, e))

    def close(self):
        if self.s:
            self.s.close()
            self.s = None

    def reset(self):
        self.s.reset_input_buffer()
        self.s.reset_output_buffer()

    def baud(self, rate):
        self.s.baudrate = rate

    def data_8n1(self):
        pass

    def flow(self, mode):
        pass

    def latency(self, ms):
        pass

    def timeouts(self, rd_ms, wr_ms):
        self.s.write_timeout = wr_ms / 1000.0

    def dtr(self, on):
        self.s.dtr = on

    def rts(self, on):
        self.s.rts = on

    def write(self, data):
        n = self.s.write(bytes(data))
        if n != len(data):
            raise BoxError("short write %d of %d" % (n, len(data)))

    def read(self, count, timeout_s):
        out = b""
        end = time.time() + timeout_s
        while len(out) < count and time.time() < end:
            chunk = self.s.read(count - len(out))
            if chunk:
                out += chunk
            else:
                time.sleep(0.001)
        return out


class UfsBox:
    """Box commands seen in the capture. Every answer ends with 0x72 unless noted."""

    def __init__(self, ftdi, log=print):
        self.f = ftdi
        self.log = log

    def _tx(self, data):
        self.log("TX %s" % bytes(data[:48]).hex() + (" ... (%d bytes)" % len(data) if len(data) > 48 else ""))
        self.f.write(data)

    def _rx(self, count, timeout_s=1.0):
        r = self.f.read(count, timeout_s)
        self.log("RX %s" % r.hex())
        return r

    def cmd(self, data, answer_len, timeout_s=1.0, expect=None):
        self._tx(data)
        r = self._rx(answer_len, timeout_s) if answer_len else b""
        if expect is not None and r != expect:
            raise BoxError("command %s: expected %s, got %s" % (bytes(data).hex(), expect.hex(), r.hex()))
        return r

    def drain(self, timeout_s=0.2):
        r = self.f.read(4096, timeout_s)
        if r:
            self.log("RX (stray) %s" % r.hex())
        return r

    # What UFS sends when it connects to the box, in order, with the answers
    # Michael's box gave in two captures (identical but for the 0x45 status
    # block). (command, answer length, expected answer or None).
    IDENTIFY_9600 = [
        ("3f", 2, "62cf"),
        ("551c", 3, "0001ff"),
        ("54", 3, "66edad"),
        ("551d", 3, "0001ff"),
        ("551e", 3, "000000"),
        ("551f", 3, "00ba46"),
        ("56", 32, None),  # "UFxBoot V2.2 (c) SarasSoft 2003."
        ("4400001700", 5, "f44ce59a41"),
        ("53", 3, "cc2ec8"),
        ("41", 32, None),  # "UFS_USB V2.6 (c) SarasSoft 2005."
        ("4c1983cf10067f", 1, "2a"),
        ("4c1983cf100580", 1, "3e"),
        ("317f78", 3, "72073e"),
        ("7e", 1, "3f"),
        ("39", 194, None),
        ("38", 5, "3e2eccc83e"),
        ("4400000800", 5, "b771934ef7"),
        ("4418000800", 5, "f6e189554b"),
        ("5505", 3, "002fd1"),
    ]
    IDENTIFY_115200 = [
        ("58", 1, "5a"),
        ("36", 1, "54"),
        ("31", 1, "54"),
        ("39", 1, "3e"),
        ("45", 65, None),  # status block; one byte differs between connects
    ]

    def _script(self, steps):
        for cmd, n, want in steps:
            r = self.cmd(bytes.fromhex(cmd), n, timeout_s=3.0)
            if len(r) != n:
                raise BoxError("box did not answer %s (got %s)" % (cmd, r.hex()))
            if want is not None and r.hex() != want:
                self.log("note: %s answered %s, UFS saw %s" % (cmd, r.hex(), want))

    def identify(self):
        """Connect exactly as UFS does: line reset at 9600 baud, box
        identification, switch to 115200. Answers were the same on every
        connect, so nothing here is a fresh challenge."""
        if getattr(self.f, "native", False):
            # ngbox answers 0x56 with its own version; there is no UFS
            # identification to replay
            self.f.dtr(False)
            self.drain(0.05)
            v = self.cmd(b"\x56", 32, timeout_s=3.0)
            if not v.startswith(b"ngbox"):
                raise BoxError("not an ngbox: %s" % v.hex())
            self.log("box: %s" % v.decode("ascii", "replace").strip())
            return
        self.f.data_8n1()
        self.f.flow(FT_FLOW_NONE)
        self.f.baud(9600)
        self.f.dtr(False)
        self.f.rts(False)
        time.sleep(0.12)
        self.f.rts(True)
        time.sleep(0.2)
        self.f.rts(False)
        self.f.rts(True)
        self.f.dtr(True)
        time.sleep(0.05)
        self.drain(0.05)
        self._script(self.IDENTIFY_9600)
        self._tx(b"\x42\x10")
        time.sleep(0.12)
        self.f.baud(115200)
        time.sleep(0.05)
        self._script(self.IDENTIFY_115200)
        self.f.latency(5)
        self.f.flow(FT_FLOW_NONE)
        self._tx(b"\x42\x10")
        time.sleep(0.12)
        self.f.baud(115200)
        self.cmd(b"\x58", 1, timeout_s=3.0, expect=b"\x5a")
        self.cmd(b"\x32", 1, expect=b"\x72")
        self.f.dtr(False)

    # Line settings UFS used between flash sessions (box idle at 115200).
    def idle_mode(self):
        self.f.flow(FT_FLOW_NONE)
        self.f.latency(5)
        self.f.baud(115200)
        self.f.data_8n1()

    def repower_off(self):
        """UFS's sequence after a session ("Repowering Mobile"): leaves the phone off
        and the box idle. HYP: 0x68 01/00 and 0x67 switch the phone's supply/IBI,
        0x66 + 0xA5/0xC3 return the box to its 115200 command mode."""
        self.f.dtr(False)
        self.f.dtr(True)
        self.cmd(b"\x68\x01", 1, expect=b"\x72")
        self.cmd(b"\x67", 1, timeout_s=2.0, expect=b"\x72")
        self.f.flow(FT_FLOW_NONE)
        self.f.dtr(True)
        self.cmd(b"\x68\x00", 1, expect=b"\x72")
        self.cmd(b"\x68\x01", 1, expect=b"\x72")
        self._tx(b"\x66")
        time.sleep(0.12)
        self.f.baud(115200)
        self.f.data_8n1()
        self.cmd(b"\xa5", 1, expect=b"\xc3")
        self.f.dtr(False)
        self.drain()

    def session_start(self):
        """Start of a flash session, exactly as UFS did it (box idle before)."""
        self.f.flow(FT_FLOW_NONE)
        self.f.dtr(True)
        self._rx(1, 1.0)  # box sends 0x72
        self.cmd(b"\x78", 1, expect=b"\x3e")
        self._tx(b"\x42\x00")  # HYP: phone-side line set-up; no answer
        time.sleep(0.12)
        self.f.baud(2000000)  # FTDI divisor 0x0001
        self.cmd(b"\x32", 1, expect=b"\x72")
        self.f.flow(FT_FLOW_DTR_DSR)
        self.cmd(b"\x67", 1, timeout_s=2.0, expect=b"\x72")  # HYP: phone power-on with IBI pulse
        time.sleep(0.5)

    def boot_rom_hello(self, tries=15):
        """0x62 FF 02 93. A phone in service mode answers 92 <ASIC ID BE16> 72."""
        for _ in range(tries):
            r = self.cmd(b"\x62\xff\x02\x93", 4, timeout_s=1.5)
            if len(r) == 4 and r[0] == 0x92 and r[3] == 0x72:
                return (r[1] << 8) | r[2]
            time.sleep(0.05)
        raise BoxError("boot ROM did not answer (last %s)" % r.hex())

    def send(self, flags, payload, timeout_s=10.0):
        """0x74 <flags> <u24 BE length> <payload>: bytes for the phone.
        flags 0x80: boot ROM upload, 0x0C: loader-to-algorithm upload,
        0x21/0x22: algorithm messages (HYP: which of the phone's channels)."""
        n = len(payload)
        self._tx(bytes([0x74, flags, (n >> 16) & 0xFF, (n >> 8) & 0xFF, n & 0xFF]) + payload)

    def status(self):
        """0x77 FF 40 00 00 00: one status byte, then 0x72. Not logged, because
        it is polled hundreds of times; wait_status logs the changes."""
        self.f.write(b"\x77\xff\x40\x00\x00\x00")
        r = self.f.read(2, 1.0)
        if len(r) != 2 or r[1] != 0x72:
            self.log("status poll answered %s" % r.hex())
            raise BoxError("bad status answer %s" % r.hex())
        return r[0]

    def wait_status(self, want, timeout_s, poll_s=0.0):
        """Poll the status byte until it is one of want. Logs each change."""
        end = time.time() + timeout_s
        last = None
        n = 0
        while time.time() < end:
            s = self.status()
            n += 1
            if s != last:
                self.log("status %02x (poll %d)" % (s, n))
                last = s
            if s in want:
                return s
            if poll_s:
                time.sleep(poll_s)
        raise BoxError("status stayed %02x for %.0f s, wanted %s" % (last, timeout_s, "/".join("%02x" % w for w in want)))

    def wait_status_mask(self, mask, value, polls):
        """UFS's wait (0x491AE8): poll 77 FF 40 until (status & mask) == value,
        at most polls times."""
        for _ in range(polls):
            st = self.status()
            if st & mask == value:
                return st
        raise BoxError("Not Rdy: status %02x after %d polls" % (st, polls))

    def message(self, msg_id, params=b"", timeout_s=10.0):
        """Algorithm message, seen in the capture as
        74 22 <u24 len> <id> <params> <check>, check = 0xFF - sum(params).
        The box answers with a status byte and 0x72."""
        body = bytes([msg_id]) + bytes(params) + bytes([(0xFF - sum(params)) & 0xFF])
        # UFS always waits for status E3 (phone idle) before a message; a
        # message sent while the status is A3 (busy) is lost.
        self.wait_status((0xE3,), timeout_s)
        self.send(0x22, body)
        r = self._rx(2, timeout_s)
        if len(r) != 2 or r[1] != 0x72:
            raise BoxError("no answer to message %02x: %s" % (msg_id, r.hex()))
        return r[0]

    def read(self, sel, reg, count, timeout_s=2.0):
        """0x77 <sel> <reg> <u24 count>: count bytes, then status, then 0x72."""
        q = bytes([0x77, sel, reg, (count >> 16) & 0xFF, (count >> 8) & 0xFF, count & 0xFF])
        r = self.cmd(q, count + 2, timeout_s=timeout_s)
        if len(r) != count + 2 or r[-1] != 0x72:
            raise BoxError("bad read answer %s" % r.hex())
        return r[:count], r[count]
