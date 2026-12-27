#pragma once
#include <microlink.h>
void setTailnet(microlink_t* ml);  // lets plat::resolve() and friends use the tunnel
