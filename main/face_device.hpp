#pragma once
#include "ui.hpp"
namespace dial {
void startFaces(Ui &u);
void saveMatrixGravity(Ui &u);
void saveFaceColor(Ui &u);
void saveFaceChoice(Ui &u, int oldIndex, bool wasDemo);
} // namespace dial
