#pragma once

#include <windows.h>

namespace fs25vr {

constexpr UINT kExitWhenAFilterSawTheStackOverflow = 0x5AF;

#pragma warning(suppress : 4717)
__declspec(noinline) inline int RecurseUntilTheStackOverflows(int depth) {
    volatile char page[4096];
    page[0] = static_cast<char>(depth);
    return RecurseUntilTheStackOverflows(depth + 1) + page[0];
}

inline DWORD WINAPI OverflowTheStack(void*) {
    return static_cast<DWORD>(RecurseUntilTheStackOverflows(0));
}

}
