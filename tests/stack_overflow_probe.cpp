#include "stack_overflow_faults.h"
#include <windows.h>

namespace {

LONG WINAPI EndTheProcessWithTheCrash(EXCEPTION_POINTERS* info) {
    const DWORD code = info->ExceptionRecord->ExceptionCode;
    TerminateProcess(GetCurrentProcess(),
                     code == EXCEPTION_STACK_OVERFLOW ? fs25vr::kExitWhenAFilterSawTheStackOverflow : code);
    return EXCEPTION_EXECUTE_HANDLER;
}

}

int main() {
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    SetUnhandledExceptionFilter(&EndTheProcessWithTheCrash);
    HANDLE thread = CreateThread(nullptr, 0, &fs25vr::OverflowTheStack, nullptr, 0, nullptr);
    if (!thread) return 1;
    WaitForSingleObject(thread, INFINITE);
    return 1;
}
