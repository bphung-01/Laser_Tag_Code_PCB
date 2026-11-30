"""
flash_esp.py
Flashes a compiled Arduino sketch (.bin) onto the WiFi ESP click through the
Nucleo running esp_programmer.c.

Why not the Arduino IDE's Upload button: esptool changes the serial port's
read timeout after every command. On Windows that re-sends the port settings
to the Nucleo's USB chip (ST-Link with J-Link firmware), which then throws away
the bytes it is holding, i.e. the ESP's replies, so the upload never connects.
This script runs the same esptool, but with one fixed timeout.

Usage (see README.md; flash_esp.bat runs it with Arduino's own Python):
    flash_esp.bat <sketch.ino.bin | folder containing one> [COM port]
"""

import glob
import os
import sys

ARDUINO = os.path.join(os.environ["LOCALAPPDATA"], "Arduino15", "packages", "esp8266")
TOOLS = sorted(glob.glob(os.path.join(ARDUINO, "hardware", "esp8266", "*", "tools")))
if not TOOLS:
    sys.exit("ESP8266 board package not found. Install it in the Arduino IDE first.")
TOOLS = TOOLS[-1]                                  # newest installed version
sys.path.insert(0, os.path.join(TOOLS, "pyserial"))
sys.path.insert(0, os.path.join(TOOLS, "esptool"))

import serial   # noqa: E402  (bundled with the ESP8266 package)
import esptool  # noqa: E402

FIXED_TIMEOUT = 30     # seconds; long enough for a flash erase


def lock_timeout():
    """Set one read timeout when esptool opens the port; ignore later changes."""
    base = serial.serialutil.SerialBase
    fget, fset = base.timeout.fget, base.timeout.fset

    def timeout_set(self, value):
        if not getattr(self, "_fixed_timeout", False):
            fset(self, value)

    base.timeout = property(fget, timeout_set)

    init = esptool.ESPLoader.__init__

    def init_fixed(self, *args, **kwargs):
        init(self, *args, **kwargs)
        self._port.timeout = FIXED_TIMEOUT
        self._port._fixed_timeout = True

    esptool.ESPLoader.__init__ = init_fixed


def find_bin(path):
    if os.path.isfile(path):
        return path
    bins = glob.glob(os.path.join(path, "**", "*.ino.bin"), recursive=True)
    if not bins:
        sys.exit("No .ino.bin found in %s. In the Arduino IDE use "
                 "Sketch > Export Compiled Binary first." % path)
    return max(bins, key=os.path.getmtime)         # newest export


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    binary = find_bin(sys.argv[1])
    port = sys.argv[2] if len(sys.argv) > 2 else "COM5"
    print("Flashing %s on %s" % (binary, port))

    lock_timeout()
    sys.argv = ["esptool.py", "--chip", "esp8266", "--port", port,
                "--baud", "115200", "--before", "no_reset", "--after", "no_reset",
                "write_flash", "--flash_mode", "dout", "--flash_size", "2MB",
                "--flash_freq", "40m", "0x0", binary]
    esptool._main()
    print("\nDone. Remove the P0 wire, then tap RST to GND to run the new program.")


if __name__ == "__main__":
    main()
