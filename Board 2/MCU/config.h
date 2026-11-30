// config.h
// Build switches, in one place so every file sees the same settings.
// PLAYER is the only difference between the Board 1 and Board 2 MCU code.

#ifndef CONFIG_H
#define CONFIG_H

// Which player this board is: 1 in Board 1/MCU, 2 in Board 2/MCU.
// Must match this board's FPGA (MY_ID in FPGA2/ir_test_top.sv:
// 4'b1010 = player 1, 4'b1100 = player 2). A mismatch is reported in the
// debug output at startup.
#define PLAYER 2

// SPI chip select to the FPGA (FPGA pin P20):
// 1 = PA11 through SW7 switch 5 ON, no jumper (the original wiring). PA11 is
//     also the WiFi ESP click's EN pin, so every FPGA transfer resets the
//     ESP, unless the click's EN pin is kept out of the socket (tape over
//     the socket's CS hole).
// 0 = PB1 (Nucleo D6) by jumper wire to FPGA P20, SW7 switch 5 OFF; PA11 is
//     held high so the ESP stays on.
#define FPGA_CS_ON_PA11 1

// 1 = cowboy duel (duel.c). 0 = scoreboard game (game.c) through the ESP8266.
#define STANDALONE_TEST 1

// Duel build only.
// 1 = two-board duel over Wi-Fi: the phone page (http://192.168.4.1 on the
//     LaserTagDuel network) starts a round on both boards at once, and each
//     LCD shows YOU WIN / YOU LOSE. Needs ESP8266/lasertag_link on both ESP
//     clicks, and SW6 test mode OFF.
// 0 = single-board test duel: SW3 starts a round and the board shoots its
//     own receiver (SW6 test mode ON).
#define DUEL_LINKED 1

#endif
