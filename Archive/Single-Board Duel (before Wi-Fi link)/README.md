# Single-board duel (before the Wi-Fi link)

A copy of the MCU and FPGA code for both boards from before the two-board
Wi-Fi duel was added. In this version:

- The cowboy duel runs on one board: SW3 starts a round, and the board hits
  its own receiver (SW6 test mode ON).
- The scoreboard game uses the E155 course ESP8266 firmware.

Only source files were copied. To build it again, copy a folder back over
`Board 1/MCU` or `Board 2/MCU` (the Segger project files live in
`segger_project` there), or `FPGA2`.
