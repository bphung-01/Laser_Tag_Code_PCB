# ESP Programmer

Programs the WiFi ESP click (ESP8266) through the Nucleo's USB cable, on the
E155 motherboard. No USB-to-serial cable and no FPGA are needed.

- `esp_programmer.c` turns the Nucleo into a USB-to-serial adapter:
  Nucleo USB ↔ PA9/PA10 ↔ click, at 115200 baud. The green LED (LD3) blinks
  once a second while it runs and flickers when data passes through.
- `flash_esp.bat` / `flash_esp.py` upload a compiled sketch to the ESP.

**Don't use the Arduino IDE's Upload button.** It can never connect through
the Nucleo: the uploader (esptool) changes the port's timeout after every
command, and on Windows that makes the Nucleo's USB chip throw away the
ESP's replies. `flash_esp.py` runs the same esptool with one fixed timeout.

## One-time setup

1. **Arduino IDE**: go to **File → Preferences → Additional boards manager
   URLs** and paste
   `https://arduino.esp8266.com/stable/package_esp8266com_index.json`.
   Then **Tools → Board → Boards Manager**, search "esp8266", and install it.
2. In the Arduino IDE, set **Tools → Board** to *Generic ESP8266 Module* and
   **Tools → Flash Size** to *2MB*. Leave the other options as they are.
3. **SW7**: all switches OFF, so nothing else is on PA9/PA10.

## Flash a sketch

1. **Nucleo**: open `segger_project/ESP_Programmer.emProject` in Segger,
   build it, and flash it to the Nucleo. Stop the debug session afterwards.
   (It borrows startup files from `Board 2/MCU/segger_project`, so keep that
   folder in place.)
2. **Compile**: open the sketch in the Arduino IDE and use
   **Sketch → Export Compiled Binary**. The `.bin` goes in the sketch's
   `build` folder.
3. **Programming mode**: put a jumper wire from the click's **P0** pin to the
   **GND** pin next to it, then briefly touch the click's **RST** pin to GND.
4. **Close the Arduino Serial Monitor** (it holds the COM port).
5. **Flash**: in a terminal in this folder run
   ```
   flash_esp.bat "..\ESP8266\hello"
   ```
   Use your sketch's folder (or its `.bin` file). The COM port defaults to
   COM5; add it at the end if yours is different, e.g.
   `flash_esp.bat "..\ESP8266\hello" COM7`. Writing takes about 30–40
   seconds and ends with "Hash of data verified".
6. **Run it**: remove the P0 wire, then tap RST to GND again.
7. **Check it**: Serial Monitor at 115200. For `ESP8266/hello` you should see
   `hello 0`, `hello 1`, ... once a second.

When you're done, flash the normal laser tag code back onto the Nucleo.

## If it doesn't work

- **Stuck on "Connecting..."**: the ESP isn't in programming mode. Check the
  P0 wire, tap RST again, and rerun the command.
- **"could not open port ... Access is denied"**: something else has the
  COM port open, usually the Serial Monitor. Close it.
- **The click's PWR LED is off**: the click isn't getting 3.3 V. Reconnect
  the ribbon cable / FPGA board.
- **Debug signs from the Nucleo**: LD3 blinking once a second means the
  bridge is running. Pressing the Nucleo's reset button with the Serial
  Monitor open prints "ESP programmer ready". Type `STATS` in the Serial
  Monitor to see how many bytes went each way and how many were garbled.
- **Check the ESP's boot mode**: set `BAUD_RATE` to 74880 in
  `esp_programmer.c`, reflash the Nucleo, and open the Serial Monitor at
  74880. After tapping RST you should see `boot mode:(1,x)` with P0 on GND
  (programming mode) or `boot mode:(3,x)` without it (normal start).
