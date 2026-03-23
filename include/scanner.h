#ifndef SCANNER_H
#define SCANNER_H

#include "peripheral.h"

int scanner_init(peripheral_t *peripheral);
int scanner_connect(peripheral_t *peripheral);
void scanner_disconnect(peripheral_t *peripheral);
int scanner_process_io(peripheral_t *peripheral);

#endif
