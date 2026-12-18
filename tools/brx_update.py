#!/usr/bin/env python3
"""BRX update tool: updates the System or one App over the board's USB cable, the Kernel stays as it is.

  brx_update.py info                       show what is installed
  brx_update.py system build/system.brxsys update the system
  brx_update.py app 0 build/bic.brxapp     update app slot 0 (0 BIC, 1 myM, 2 and 3 free)
  brx_update.py --port /dev/ttyACM0 ...    choose the port (default: the first ESP32 USB port found)
  brx_update.py --port socket://127.0.0.1:5555 ...   (the emulator)

How it works: it sends BRXUPD until the board answers BRX-UPDATE READY (a running system restarts into the
update mode by itself, a board that is booting listens during the loading ring). Then PUT sends the file,
the Kernel checks it (transport CRC, header, payload CRC) and WRITE flashes it. After the restart the tool
connects again and shows INFO, so you see the new version. Files come from tools/brx_pack.py.
Needs: pip install pyserial
"""
import argparse, sys, time, zlib

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("pyserial is missing:  pip install pyserial")

READY = b"BRX-UPDATE READY"

class Board:
    def __init__(self, port, verbose=False):
        self.port_name = port
        self.verbose = verbose
        self.ser = None

    def open(self, tries=60, delay=0.5):
        last = None
        for _ in range(tries):
            try:
                self.ser = serial.serial_for_url(self.port_name, 115200, timeout=0.05, write_timeout=5)
                return
            except (serial.SerialException, OSError) as e:
                last = e
                time.sleep(delay)
        sys.exit("cannot open %s: %s" % (self.port_name, last))

    def close(self):
        try:
            if self.ser:
                self.ser.close()
        except Exception:
            pass
        self.ser = None

    def readline(self, timeout):
        end = time.time() + timeout
        buf = b""
        while time.time() < end:
            try:
                c = self.ser.read(1)
            except (serial.SerialException, OSError):
                return None
            if c:
                if c == b"\n":
                    line = buf.strip()
                    if self.verbose:
                        print("<", line.decode("ascii", "replace"))
                    return line
                buf += c
        return b""

    def sync(self, timeout=40):
        """sends BRXUPD until the kernel's update mode answers; reconnects when the port disappears"""
        end = time.time() + timeout
        if self.ser is None:
            self.open()
        while time.time() < end:
            try:
                self.ser.write(b"BRXUPD\n")
                self.ser.flush()
            except (serial.SerialException, OSError):
                self.close()
                time.sleep(0.5)
                self.open()
                continue
            t0 = time.time()
            while time.time() - t0 < 0.4:
                line = self.readline(0.2)
                if line is None:
                    self.close()
                    time.sleep(0.5)
                    self.open()
                    break
                if line.startswith(READY):
                    time.sleep(0.2)
                    self.ser.reset_input_buffer()
                    return line.decode()
        sys.exit("the board did not enter the update mode (is it powered and connected?)")

    def cmd(self, text, timeout=10):
        self.ser.write(text.encode() + b"\n")
        self.ser.flush()
        lines = []
        end = time.time() + timeout
        while time.time() < end:
            line = self.readline(1)
            if line:
                lines.append(line.decode("ascii", "replace"))
                if line.startswith(b"OK") or line.startswith(b"ERR") or line == b"END" or line.startswith(b"WRITING") or line.startswith(b"REBOOTING"):
                    return lines
        return lines

def show_info(b):
    for l in b.cmd("INFO"):
        print("  " + l)

def put(b, target, path):
    data = open(path, "rb").read()
    crc = zlib.crc32(data) & 0xFFFFFFFF
    print("sending %s (%d bytes, crc %08x) to %s" % (path, len(data), crc, "SYSTEM" if target == "S" else "APP " + target))
    r = b.cmd("PUT %s %d %08x" % (target, len(data), crc))
    if not r or not r[-1].startswith("OK"):
        sys.exit("the board refused: " + " / ".join(r))
    sent = 0
    while sent < len(data):
        chunk = data[sent:sent + 256]
        b.ser.write(chunk)
        sent += len(chunk)
        if sent % 16384 < 256:
            print("  %3d%%" % (sent * 100 // len(data)), end="\r", flush=True)
    b.ser.flush()
    print("  100%")
    end = time.time() + 30
    while time.time() < end:
        line = b.readline(1)
        if line and line.startswith(b"OK"):
            print("checked by the kernel:", line.decode())
            return
        if line and line.startswith(b"ERR"):
            sys.exit("the board rejected the image: " + line.decode())
    sys.exit("no answer from the board after the upload")

def write_and_verify(b):
    r = b.cmd("WRITE", timeout=60)
    for l in r:
        print("  " + l)
    if any(l.startswith("ERR") for l in r):
        sys.exit("flash failed, nothing was changed on the running system")
    print("restarting...")
    b.close()
    time.sleep(2)
    b.open()
    b.sync(60)
    print("installed now:")
    show_info(b)

def find_port():
    for p in list_ports.comports():
        if p.vid == 0x303A:           # Espressif USB-Serial-JTAG
            return p.device
    ports = list(list_ports.comports())
    if ports:
        return ports[0].device
    sys.exit("no serial port found, use --port")

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    ap.add_argument("-v", "--verbose", action="store_true")
    ap.add_argument("--no-write", action="store_true", help="send and check the file, do not flash it")
    sub = ap.add_subparsers(dest="what", required=True)
    sub.add_parser("info")
    s = sub.add_parser("system"); s.add_argument("file")
    a = sub.add_parser("app"); a.add_argument("slot", type=int, choices=range(4)); a.add_argument("file")
    sub.add_parser("boot")
    args = ap.parse_args()

    b = Board(args.port or find_port(), args.verbose)
    print("connecting to", b.port_name)
    b.open()
    print(b.sync())
    if args.what == "info":
        show_info(b)
    elif args.what == "boot":
        b.cmd("BOOT", timeout=2)
    else:
        target = "S" if args.what == "system" else str(args.slot)
        put(b, target, args.file)
        if args.no_write:
            print("checked only (--no-write). The board stays in update mode, use 'boot' to restart it.")
        else:
            write_and_verify(b)
    b.close()

if __name__ == "__main__":
    main()
