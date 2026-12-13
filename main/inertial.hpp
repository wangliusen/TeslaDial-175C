#pragma once
#include "motion.hpp"
namespace dial {
Mount startInertial();
bool saveMount(const Mount &m);
Reading localMotion(bool driving, Bias bias, bool enabled);
} // namespace dial
