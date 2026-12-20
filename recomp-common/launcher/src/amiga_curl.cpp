// SPDX-License-Identifier: GPL-3.0-only
// Part of recomp-common: https://github.com/tmcleroy/recomp-common
// AmigaOS 4: curl's requests made by the program itself with libcurl (the SDK's, for clib4, linked in with its
// OpenSSL), as winhttp_curl.h makes them on Windows: no curl program is needed beside the launcher, and no AmiSSL.
// The certificates https checks the server's with are the ones AmiSSL installs, in DEVS:AmiSSL/Certs (or curl's
// bundle, DEVS:curl-ca-bundle.crt, where there is no such folder). curl_request() reads the arguments; any other one, and
// run_program says the program did not start.
#ifdef __amigaos4__
#include "amiga_curl.h"
#include "winhttp_curl.h"

#include <curl/curl.h>

#include <cstdio>
#include <filesystem>
#include <system_error>
#include <mutex>

namespace launcher {

namespace {

size_t to_string(char* data, size_t size, size_t count, void* to) {
    static_cast<std::string*>(to)->append(data, size * count);
    return size * count;
}

size_t to_file(char* data, size_t size, size_t count, void* to) {
    return std::fwrite(data, size, count, static_cast<std::FILE*>(to)) * size;
}

bool folder_exists(const char* path) {
    std::error_code error;
    return std::filesystem::is_directory(path, error);
}

}  // namespace

int amiga_curl(const std::vector<std::string>& args, std::string* output) {
    const CurlRequest r = curl_request(args);
    if (!r.ok) {
        return -1;
    }
    static std::once_flag once;
    std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    CURL* curl = curl_easy_init();
    if (!curl) {
        return -1;
    }
    std::string body;
    std::FILE* file = nullptr;
    if (!r.output_file.empty()) {
        file = std::fopen(r.output_file.c_str(), "wb");
        if (!file) {
            curl_easy_cleanup(curl);
            return 23;  // (curl's: the output could not be written)
        }
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, to_file);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, file);
    } else {
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, to_string);
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    }
    curl_easy_setopt(curl, CURLOPT_URL, r.url.c_str());
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, r.follow ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, r.fail ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, r.user_agent.empty() ? "curl/" LIBCURL_VERSION : r.user_agent.c_str());
    // (the certificates AmiSSL installs and keeps up to date, a folder of them; else curl's bundle, if there is one,
    // which an old install may have, and which may be years old)
    if (folder_exists("DEVS:AmiSSL/Certs")) {
        curl_easy_setopt(curl, CURLOPT_CAINFO, nullptr);
        curl_easy_setopt(curl, CURLOPT_CAPATH, "DEVS:AmiSSL/Certs");
    } else {
        curl_easy_setopt(curl, CURLOPT_CAINFO, "DEVS:curl-ca-bundle.crt");
    }
    if (r.connect_timeout > 0) {
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, static_cast<long>(r.connect_timeout));
    }
    if (r.max_time > 0) {
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, static_cast<long>(r.max_time));
    }
    if (r.speed_time > 0) {
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, static_cast<long>(r.speed_time));
        curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    }
    curl_slist* headers = nullptr;
    for (const std::string& header : r.headers) {
        headers = curl_slist_append(headers, header.c_str());
    }
    if (headers) {
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    }
    if (r.has_body) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, r.body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(r.body.size()));
    }
    if (r.method != "GET" && r.method != "POST") {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, r.method.c_str());
    }
    CURLcode code = CURLE_OK;
    long status = 0;
    for (int attempt = 0;; attempt++) {
        body.clear();
        code = curl_easy_perform(curl);
        status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
        const bool again = code == CURLE_OPERATION_TIMEDOUT || code == CURLE_COULDNT_CONNECT || status == 408 || status == 429 || status >= 500;
        if (!again || attempt >= r.retry || file) {
            break;  // (a file's download is not tried again: what came is in it)
        }
    }
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (file) {
        std::fclose(file);
    }
    if (output) {
        *output = body + curl_write_out(r.write_out, static_cast<int>(status));
    }
    return static_cast<int>(code);  // (curl's exit codes are libcurl's: 0, 22 for -f's error status, 28 for a timeout)
}

}  // namespace launcher
#endif
