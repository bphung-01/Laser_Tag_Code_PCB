// web.h
// Talks to this board's ESP8266 over USART1

#ifndef WEB_H
#define WEB_H

#include <stdint.h>
#include "STM32L432KC_USART.h"

// USART must be USART1
void webInit(USART_TypeDef *usart);

// Sending the duel page blocks for about 0.2 s; status replies take ~4 ms.
void webService(uint32_t now);

// Sends linked messages to the other board. 
void linkSend(const char *msg);

#endif
