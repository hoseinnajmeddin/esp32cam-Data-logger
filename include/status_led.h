#pragma once
#include <stdint.h>

namespace statusLed {
void begin();               // First action in setup: single LED on.
bool startTask();           // Independent of blocking SD operations.
void ready();
void received(uint64_t ms);
void syncedThrough(uint64_t rxMs);
void warning();             // Latched off, but does not stop file recording.
void fault();               // Immediate off, even if setup/task creation failed.
}
