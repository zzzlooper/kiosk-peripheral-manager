#ifndef EVENT_H
#define EVENT_H

#include "peripheral.h"

typedef enum {
    EVENT_SCAN_RECEIVED = 0,
    EVENT_CARD_RESPONSE,
    EVENT_CARD_TIMEOUT,
    EVENT_PRINT_ACK,
    EVENT_PRINT_ERROR,
    EVENT_PARSE_ERROR
} event_type_t;

typedef struct {
    event_type_t type;
    device_type_t device_type;
    char device_name[32];
    char payload[512];
    char id[64];
    char status[64];
    int amount;
} event_t;

#endif
