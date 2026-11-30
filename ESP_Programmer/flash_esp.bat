@echo off
rem Flashes a compiled sketch onto the ESP click through the Nucleo.
rem Usage: flash_esp.bat <sketch.ino.bin or sketch folder> [COM port]
rem Uses the Python that comes with the Arduino ESP8266 board package.
setlocal
for /d %%D in ("%LOCALAPPDATA%\Arduino15\packages\esp8266\tools\python3\*") do set "PY=%%D\python3.exe"
if not defined PY (
    echo ESP8266 board package not found. Install it in the Arduino IDE first.
    exit /b 1
)
"%PY%" "%~dp0flash_esp.py" %*
