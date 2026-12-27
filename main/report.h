// Finds out why the watch restarted, for a screen that can be photographed.
#pragma once
#include <string>

struct Model;
std::string restartReport();        // empty after a normal start. Call it once
void keepNotes(const Model& m);     // call it often: remembers how things were going
