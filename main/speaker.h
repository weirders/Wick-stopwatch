// Records and plays the spoken messages of the timers. They are kept in the flash partition "assets", 256 KB for each timer.
#pragma once
#include "voice_box.h"

VoiceBox& voiceBox();
void voiceBoxWork();       // call it regularly, from the task that owns the microphone
bool voiceBoxSpeaking();   // the microphone has to be off, because it shares its chip with the speaker
