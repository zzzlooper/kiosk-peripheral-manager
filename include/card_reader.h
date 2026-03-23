#ifndef CARD_READER_H
#define CARD_READER_H

#include "peripheral.h"

int card_reader_init(peripheral_t *peripheral);
int card_reader_connect(peripheral_t *peripheral);
void card_reader_disconnect(peripheral_t *peripheral);
int card_reader_process_io(peripheral_t *peripheral);

#endif
