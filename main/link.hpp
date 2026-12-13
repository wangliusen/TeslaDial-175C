#pragma once
#include "model.hpp"
namespace dial {
void startLink(Snapshot &boot, int &light, Preferences &prefs);
void readLink(Snapshot &s);
bool requestLink(const Request &request);
} // namespace dial
