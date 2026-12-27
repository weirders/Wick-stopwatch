#include "pc_link.h"

#include <ctype.h>
#include <stdlib.h>

bool parseKeys(const std::string& text, KeyPress& out) {
  KeyPress k;
  std::string part;
  for (size_t i = 0; i <= text.size(); i++) {
    if (i < text.size() && text[i] != '+') {
      if (text[i] != ' ') part += tolower((unsigned char)text[i]);
      continue;
    }
    if (k.code) return false;  // the key itself comes last
    if (part == "ctrl") k.mods |= 1;
    else if (part == "shift") k.mods |= 2;
    else if (part == "alt") k.mods |= 4;
    else if (part == "win" || part == "cmd") k.mods |= 8;
    else if (part == "space") k.code = 0x2C;
    else if (part.size() == 1 && part[0] >= 'a' && part[0] <= 'z') k.code = 4 + part[0] - 'a';
    else if (part.size() == 1 && part[0] >= '1' && part[0] <= '9') k.code = 0x1E + part[0] - '1';
    else if (part == "0") k.code = 0x27;
    else if (part.size() > 1 && part[0] == 'f' && isdigit((unsigned char)part[1])) {
      const int n = atoi(part.c_str() + 1);
      if (part != "f" + std::to_string(n) || n < 1 || n > 24) return false;
      k.code = n <= 12 ? 0x3A + n - 1 : 0x68 + n - 13;
    } else {
      return false;
    }
    part.clear();
  }
  if (!k.code) return false;
  out = k;
  return true;
}
