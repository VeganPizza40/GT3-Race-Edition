#pragma once

// Fetching over HTTPS (the Mod Shop, net/mod_site.h), with what the system has: libcurl on macOS and Linux, WinHTTP on
// Windows. Certificates are always checked. Only https:// addresses are taken, and no redirect is followed (plain
// http:// only for 127.0.0.1, the tests' server).

#include "base/bytes.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace gt3r::net {

struct WebReply {
    int status = 0;                             // 0: no answer (`error` says why)
    std::string error;                          // for the player; empty when an answer came whole
    std::map<std::string, std::string> headers; // names in lower case
    bool ok() const { return error.empty() && status == 200; }
};

// One connection, kept open between requests; used by one thread.
class WebClient {
public:
    using Sink = std::function<bool(const u8*, size_t)>; // false stops the request

    WebClient();
    ~WebClient();
    WebClient(const WebClient&) = delete;
    WebClient& operator=(const WebClient&) = delete;

    static bool available(); // this build can fetch
    // Gets `url`, its body in pieces to `sink` whatever the status. `cancel` set stops it within a moment.
    WebReply get(const std::string& url, const Sink& sink, const std::atomic<bool>* cancel = nullptr);
    // The same, whole: at most `max` bytes (more is an error).
    WebReply get(const std::string& url, Bytes& body, size_t max, const std::atomic<bool>* cancel = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

bool web_address_allowed(const std::string& url); // (exposed for tests)

} // namespace gt3r::net
