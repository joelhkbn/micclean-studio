#pragma once
#include "app/console.h"

namespace mc {

// Runs numeric DSP / IO / chain checks. Returns number of failed checks.
int runSelfTest(Console& con);

} // namespace mc
