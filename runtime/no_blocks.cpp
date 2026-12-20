// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of cps2recomp.
// Modified for s16recomp, 2026-12-20: taken from cps2recomp (see cpu/COMMIT).
//
// The build without translated code: everything runs in the interpreter.
#include "native.h"

namespace cps2recomp {
const NativeCode kNativeCode = {nullptr, 0, nullptr, 0, nullptr, 0, "s16recomp: built with no translated code"};
} // namespace cps2recomp
