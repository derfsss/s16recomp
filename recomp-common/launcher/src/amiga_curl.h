// SPDX-License-Identifier: GPL-3.0-only
// Part of recomp-common: https://github.com/tmcleroy/recomp-common
#pragma once
// AmigaOS 4: curl's requests made with the SDK's libcurl, linked in (amiga_curl.cpp). A project turns it on with
// RECOMP_AMIGA_CURL and links curl, ssl, crypto and z (launcher.cmake does, for the launcher).

#include <string>
#include <vector>

namespace launcher {

// curl's exit code, or -1: an argument it does not make
int amiga_curl(const std::vector<std::string>& args, std::string* output);

}  // namespace launcher
