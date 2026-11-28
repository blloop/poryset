#ifndef MACOS_PREFIX_H
#define MACOS_PREFIX_H

// Included before every source file on macOS (see poryset.pro).
//
// Qt 6.10's qyieldcpu.h calls __yield() on Apple Silicon without declaring it.
// Newer Apple clang (Xcode 26.4 and later) rejects that with "implicitly
// declaring library function '__yield'". <arm_acle.h> declares it. Newer Qt
// versions call __builtin_arm_yield() instead, so this is harmless there.
#if defined(__APPLE__) && defined(__aarch64__)
#include <arm_acle.h>
#endif

#endif // MACOS_PREFIX_H
