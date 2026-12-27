// What a Bluetooth message or an address tells about a device. For spotter.cpp.
#pragma once
#include "spotter.h"
void identifyAdvert(const uint8_t* data, size_t n, Sight& s);  // sets the kind and the label
const char* knownFor(const Sight& s);                          // what its maker makes, "" when that is not known
const char* callsItself(const Found& f);                       // the kind of device in its messages, "" when they do not say
bool sameKind(const Advert& a, const Advert& b);               // the same fields, with other values in them
