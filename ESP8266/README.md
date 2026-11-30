# ESP8266 (WiFi ESP click) sketches

| Sketch | What it does |
|---|---|
| `hello/` | Prints `hello N` once a second. Use it to check that flashing works. |
| `lasertag_link/` | Firmware for the two-board cowboy duel. |

Flash them through the Nucleo with `ESP_Programmer/flash_esp.bat` (see
`ESP_Programmer/README.md`). The Arduino IDE's Upload button doesn't work
through the Nucleo.

## lasertag_link

Both ESP clicks run this sketch, with one setting changed at the top of
`lasertag_link.ino`:

| Click | Setting | Role |
|---|---|---|
| Board 1 | `#define ROLE_HOST 1` | Creates the **LaserTagDuel** Wi-Fi network and serves the duel page at http://192.168.4.1 |
| Board 2 | `#define ROLE_HOST 0` | Joins LaserTagDuel |

The two ESPs pass short `#LT:...` messages between the MCUs (START, ACK,
LOST), and tell their MCU when the other ESP is reachable (`LINK,1` /
`LINK,0`). The host also passes web requests to its MCU using the same
protocol as the E155 course firmware.

### Flashing both clicks

For each click:

1. Set `ROLE_HOST` (1 for Board 1's click, 0 for Board 2's).
2. In the Arduino IDE (board *Generic ESP8266 Module*, flash size *2MB*):
   **Sketch → Export Compiled Binary**.
3. Put the click in programming mode: P0 wire to GND, tap RST to GND.
4. From `ESP_Programmer`, run `flash_esp.bat "..\ESP8266\lasertag_link"`.
5. Remove the P0 wire and tap RST.

Set `ROLE_HOST` back to 1 when you're done, so the file in the repo matches
Board 1.

### Playing

1. Both Nucleos run the MCU code with `config.h` set to
   `STANDALONE_TEST 1` and `DUEL_LINKED 1` (the default).
2. **SW6 test mode OFF** on both boards, so your own shots don't count.
3. Power both boards. After a few seconds both LCDs change from
   "Waiting for P2/P1" to "Start on phone".
4. On a phone, join the **LaserTagDuel** Wi-Fi and open http://192.168.4.1.
5. Press **Start duel** (or SW3 on either board). Holster, wait for
   "DRAW!", draw and fire. The LCDs show YOU WIN / YOU LOSE, and the page
   shows the winner.
