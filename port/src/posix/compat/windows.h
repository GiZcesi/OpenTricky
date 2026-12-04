/*
 * windows.h for the Linux and Switch builds: the Win32 vocabulary and the
 * host primitives xboxrecomp's platform layer implements on POSIX. Only on
 * the include path when not building for Windows (port/CMakeLists.txt).
 */
#ifndef OT_COMPAT_WINDOWS_H
#define OT_COMPAT_WINDOWS_H
#include "platform/xbox_winnt.h"
#include "platform/win32_compat.h"
#include "ot_posix.h"

/* Paths on these hosts are UTF-8; launcher.c asks for the ANSI code page to
 * decide whether a conversion is needed. */
#ifndef CP_UTF8
#define CP_UTF8 65001
#endif
static inline UINT GetACP(void) { return CP_UTF8; }

#endif
