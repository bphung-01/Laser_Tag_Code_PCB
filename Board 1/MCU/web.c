// web.c
// Answers the web page's requests and carries board-to-board messages.
// See web.h.

#include <string.h>
#include "web.h"
#include "duel.h"
#include "duelpage.h"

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

void webService(uint32_t now) {
    char line[64];
    if (!uart) return;

    // Handle every complete line waiting, so link messages aren't delayed
    // behind each other.
    while (uartReadLine(line, sizeof(line))) {
        // A message from the other board (or this board's ESP)
        char *msg = strstr(line, LINK_PREFIX);
        if (msg) {
            duelLinkLine(msg + LINK_PREFIX_LEN, now);
            continue;
        }
        // Skip anything that isn't a request (for example ESP8266 boot noise).
        char *request = strstr(line, "/REQ:");
        if (request) handleRequest(request + 5, now);
    }
}
