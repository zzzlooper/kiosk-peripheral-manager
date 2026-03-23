#ifndef PRINTER_H
#define PRINTER_H

#include "peripheral.h"

int printer_init(peripheral_t *peripheral);
int printer_connect(peripheral_t *peripheral);
void printer_disconnect(peripheral_t *peripheral);
int printer_process_io(peripheral_t *peripheral);

#endif
