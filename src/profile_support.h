#pragma once
#include "recovery.h"
namespace vice_recovery {
void initialize();
bool freeRoam();
bool phoneOpen();
Profile sample();
void begin();
void reset();
void release(Profile target,double sampleAge,double restoredClock);
void verify(double stepClock);
bool fastPress();
} // namespace vice_recovery