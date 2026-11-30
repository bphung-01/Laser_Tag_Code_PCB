// web.c
// Answers the web page's requests and carries board-to-board messages.
// See web.h.

#include <string.h>
#include "config.h"
#include "web.h"

#if STANDALONE_TEST
#include "duel.h"
#include "duelpage.h"
#else
#include "game.h"
#include "webpage.h"
#endif

#define LINK_PREFIX     "#LT:"
#define LINK_PREFIX_LEN 4

static USART_TypeDef *uart;

void webInit(USART_TypeDef *usart) {
    uart = usart;
}

void linkSend(const char *msg) {
    if (!uart) return;
    sendString(uart, LINK_PREFIX);
    sendString(uart, (char *)msg);
    sendString(uart, "\n");
}

#if STANDALONE_TEST
///////////////////////////////////////////////////////////////////////////////
// Duel build
///////////////////////////////////////////////////////////////////////////////

static void sendDuelStatus(uint32_t now) {
    char reply[96];
    strcpy(reply, "<!DOCTYPE html><html>");
    size_t n = strlen(reply);
    duelStatusLine(reply + n, (int)(sizeof(reply) - n - 8), now);
    strcat(reply, "</html>");
    sendString(uart, reply);
}

static void handleRequest(const char *path, uint32_t now) {
    if (strcmp(path, "duelstate") == 0) {
        sendDuelStatus(now);
    } else if (strcmp(path, "duel") == 0) {
        duelWebStart(now);
        sendDuelStatus(now);
    } else {
        sendString(uart, (char *)duelpage);
    }
}

#else
///////////////////////////////////////////////////////////////////////////////
// Scoreboard build
///////////////////////////////////////////////////////////////////////////////

// Appends `value` in decimal at `p`; returns the new end of the string.
static char *appendNumber(char *p, uint32_t value) {
    char digits[10];
    int  n = 0;
    do {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (n) *p++ = digits[--n];
    return p;
}

static void sendStatus(uint32_t now) {
    char  reply[80];
    char *p = reply;

    strcpy(p, "<!DOCTYPE html><html>LT,");
    p += strlen(p);
    p = appendNumber(p, (uint32_t)gamePhase());   *p++ = ',';
    p = appendNumber(p, (uint32_t)gameLives());   *p++ = ',';
    p = appendNumber(p, (uint32_t)gameHits());    *p++ = ',';
    p = appendNumber(p, (uint32_t)gamePlayer());  *p++ = ',';
    p = appendNumber(p, gameElapsedMs(now));
    strcpy(p, "</html>");

    sendString(uart, reply);
}

static void handleRequest(const char *path, uint32_t now) {
    if (strcmp(path, "state") == 0) {
        sendStatus(now);
    } else if (strcmp(path, "start") == 0) {
        gameStart(now);
        sendStatus(now);
    } else if (strcmp(path, "reset") == 0) {
        gameReset();
        sendStatus(now);
    } else {
        sendString(uart, (char *)webpage);
    }
}
#endif

void webService(uint32_t now) {
    char line[64];
    if (!uart) return;

    // Handle every complete line waiting, so link messages aren't delayed
    // behind each other.
    while (uartReadLine(line, sizeof(line))) {
#if STANDALONE_TEST
        // A message from the other board (or this board's ESP)
        char *msg = strstr(line, LINK_PREFIX);
        if (msg) {
            duelLinkLine(msg + LINK_PREFIX_LEN, now);
            continue;
        }
#endif
        // Skip anything that isn't a request (for example ESP8266 boot noise).
        char *request = strstr(line, "/REQ:");
        if (request) handleRequest(request + 5, now);
    }
}
