// The watch as a USB drive with the log of the scanner on it. The chip has one USB plug inside, which normally belongs to the
// port that setup.py and the flashing use. So the drive is a mode of its own: the watch restarts into it, and any other start,
// also after a crash, is a normal one with that port.
#pragma once
void nextStartIsUsbDrive();
bool usbDriveAsked();      // once: a start after this one is normal. Also gives the plug back to the port when needed
[[noreturn]] void usbDrive();
