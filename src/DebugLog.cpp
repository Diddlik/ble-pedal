#include "DebugLog.h"

HWCDC UsbLog;

void dbg(const char* fmt, ...) {
    char buf[192];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    UsbLog.write((const uint8_t*)buf, strlen(buf));
    Serial.print(buf);          // zusätzlich auf UART0 für Adapter-Logs
}