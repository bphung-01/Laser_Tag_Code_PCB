// web.h
// Talks to this board's ESP8266 over USART1 (125000 baud): answers the web
// page's requests, and carries messages to and from the other board.
//
// Web requests (ESP8266/lasertag_link on Board 1's click, or the E155 course
// web server firmware, which works the same way):
//   - For every browser request the ESP sends one line: "/REQ:<path>\n".
//     http://192.168.4.1/start arrives as "/REQ:start", the home page as "/REQ:".
//   - It then forwards whatever the MCU sends back, until it sees "</html>"
//     or 200 ms pass with no bytes. A reply under 10 bytes counts as no reply.
//   - It never speaks first, so the pages poll for the status.
//
// Board-to-board messages (two-board duel, ESP8266/lasertag_link only):
//   Lines starting with "#LT:" are not web traffic. linkSend() sends one; the
//   ESP passes it to the other board's ESP, which writes it to that MCU.
//   Incoming "#LT:" lines go to duelLinkLine() (duel.c).
//
// Scoreboard build (config.h STANDALONE_TEST 0):
//   /state   reply with the status line
//   /start   begin a game, reply with the status line
//   /reset   back to idle, reply with the status line
//   others   reply with the scoreboard page (webpage.h)
//   Status line:
//     <!DOCTYPE html><html>LT,<phase>,<lives>,<hits>,<player>,<ms></html>
//     phase: 0 idle, 1 countdown, 2 live, 3 over (game.h)
//     player: 1 or 2, which player this board is
//     ms: time since the game went live
//
// Duel build (STANDALONE_TEST 1):
//   /duel       start a round, reply with the duel status line
//   /duelstate  reply with the duel status line
//   others      reply with the duel page (duelpage.h)
//   Duel status line: <!DOCTYPE html><html>DL,...</html> (see duelStatusLine
//   in duel.h)

#ifndef WEB_H
#define WEB_H

#include <stdint.h>
#include "STM32L432KC_USART.h"

// `usart` must be USART1, already set up with initUSART() and
// uartEnableRxInterrupt().
void webInit(USART_TypeDef *usart);

// Call every main-loop pass. `now` is the 1 ms tick count.
// Sending the full scoreboard page blocks for about a second; the duel page
// about 0.2 s; status replies take ~4 ms.
void webService(uint32_t now);

// Sends "#LT:<msg>\n" to the other board. Does nothing before webInit().
void linkSend(const char *msg);

#endif
