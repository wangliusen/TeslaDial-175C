#pragma once
#include "model.hpp"
#include "link_timing.hpp"
namespace dial {
void startLink(Snapshot &boot, int &light, Preferences &prefs, void (*wakeDisplay)());
DriveTiming readLink(Snapshot &s);
void drivePresented(DriveTiming timing, int64_t completed, bool directSpeed);
bool requestLink(const Request &request);
} // namespace dial
