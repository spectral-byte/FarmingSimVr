#pragma once

#include <cstdio>
#include <string>
#include <windows.h>

namespace fs25vr {

inline std::string HresultHex(HRESULT hr) {
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08lX", static_cast<unsigned long>(hr));
    return text;
}

}
