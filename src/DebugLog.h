#pragma once

#include <Arduino.h>
#include "HWCDC.h"

// Log über die USB-C-Buchse (nativer USB-Port des Super Mini) und UART0.
// Core 2.0.17 hat einen Compile-Fehler bei ARDUINO_USB_CDC_ON_BOOT=1,
// deshalb eine eigene HWCDC-Instanz statt des globalen CDC-Switches.
extern HWCDC UsbLog;

// printf-Style-Log, geht an USB-CDC und UART0.
void dbg(const char* fmt, ...);