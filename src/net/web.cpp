#include "net/web.h"

#include "gt3r_version.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#define GT3R_WEB_WINHTTP 1
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#elif defined(GT3R_HAVE_CURL)
#include <curl/curl.h>
#endif

namespace gt3r::net {

namespace {

[[maybe_unused]] void add_header(WebReply& r, std::string_view line) {
    const size_t c = line.find(':');
    if (c == std::string_view::npos) return;
    std::string name(line.substr(0, c));
    for (char& ch : name) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    std::string_view v = line.substr(c + 1);
    while (!v.empty() && std::isspace(static_cast<unsigned char>(v.front()))) v.remove_prefix(1);
    while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back()))) v.remove_suffix(1);
    r.headers[name] = std::string(v);
}

[[maybe_unused]] std::string agent() { return std::string("GT3-Race-Edition/") + GT3R_VERSION; }

} // namespace

bool web_address_allowed(const std::string& url) {
    if (url.size() > 2048) return false;
    for (const char c : url)
        if (static_cast<unsigned char>(c) <= 0x20 || static_cast<unsigned char>(c) >= 0x7F) return false;
    return url.rfind("https://", 0) == 0 || url.rfind("http://127.0.0.1:", 0) == 0;
}

WebReply WebClient::get(const std::string& url, Bytes& body, size_t max, const std::atomic<bool>* cancel) {
    body.clear();
    bool big = false;
    WebReply r = get(url, [&](const u8* p, size_t n) {
        if (n > max - body.size()) return big = true, false;
        body.insert(body.end(), p, p + n);
        return true;
    }, cancel);
    if (big) r.error = "The answer was too long.";
    return r;
}

#if defined(GT3R_WEB_WINHTTP)

struct WebClient::Impl {
    HINTERNET session = nullptr, connection = nullptr;
    std::wstring host;
    INTERNET_PORT port = 0;
    ~Impl() {
        if (connection) WinHttpCloseHandle(connection);
        if (session) WinHttpCloseHandle(session);
    }
};

namespace {
std::wstring wide(const std::string& ascii) { return std::wstring(ascii.begin(), ascii.end()); }
struct Handle {
    HINTERNET h;
    ~Handle() { if (h) WinHttpCloseHandle(h); }
};
std::string win_error(DWORD e) {
    if (e == ERROR_WINHTTP_TIMEOUT) return "The connection timed out.";
    if (e == ERROR_WINHTTP_SECURE_FAILURE) return "The secure connection could not be checked.";
    return "Could not connect (" + std::to_string(e) + ").";
}
} // namespace

bool WebClient::available() { return true; }
WebClient::WebClient() : impl_(std::make_unique<Impl>()) {}
WebClient::~WebClient() = default;

WebReply WebClient::get(const std::string& url, const Sink& sink, const std::atomic<bool>* cancel) {
    WebReply r;
    auto fail = [&](std::string why) { return r.error = std::move(why), r; };
    if (!web_address_allowed(url)) return fail("The address is not allowed.");
    Impl& w = *impl_;
    if (!w.session) {
        w.session = WinHttpOpen(wide(agent()).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!w.session) // (before Windows 8.1)
            w.session = WinHttpOpen(wide(agent()).c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!w.session) return fail(win_error(GetLastError()));
        WinHttpSetTimeouts(w.session, 15000, 15000, 30000, 30000);
        DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(w.session, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls);
    }
    const std::wstring full = wide(url);
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof u;
    u.dwHostNameLength = u.dwUrlPathLength = u.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(full.c_str(), DWORD(full.size()), 0, &u)) return fail(win_error(GetLastError()));
    const std::wstring host(u.lpszHostName, u.dwHostNameLength);
    std::wstring path(u.lpszUrlPath, u.dwUrlPathLength);
    path.append(u.lpszExtraInfo, u.dwExtraInfoLength);
    if (!w.connection || w.host != host || w.port != u.nPort) {
        if (w.connection) WinHttpCloseHandle(w.connection);
        w.connection = WinHttpConnect(w.session, host.c_str(), u.nPort, 0);
        if (!w.connection) return fail(win_error(GetLastError()));
        w.host = host, w.port = u.nPort;
    }
    Handle q{WinHttpOpenRequest(w.connection, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)};
    if (!q.h) return fail(win_error(GetLastError()));
    DWORD off = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(q.h, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off);
    if (!WinHttpSendRequest(q.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(q.h, nullptr))
        return fail(win_error(GetLastError()));
    DWORD status = 0, len = sizeof status;
    WinHttpQueryHeaders(q.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
    r.status = int(status);
    len = 0;
    WinHttpQueryHeaders(q.h, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &len, WINHTTP_NO_HEADER_INDEX);
    if (len && len < (1u << 20)) {
        std::wstring raw(len / sizeof(wchar_t) + 1, L'\0');
        if (WinHttpQueryHeaders(q.h, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX, raw.data(), &len, WINHTTP_NO_HEADER_INDEX)) {
            std::string line;
            for (const wchar_t c : raw) {
                if (c == L'\0') break;
                if (c == L'\n') add_header(r, line), line.clear();
                else if (c != L'\r') line += c < 0x80 ? char(c) : '?';
            }
        }
    }
    std::vector<u8> buf(64 * 1024);
    u64 got = 0;
    for (;;) {
        if (cancel && *cancel) return fail("Cancelled.");
        DWORD n = 0;
        if (!WinHttpReadData(q.h, buf.data(), DWORD(buf.size()), &n)) return fail(win_error(GetLastError()));
        if (!n) break;
        got += n;
        if (!sink(buf.data(), n)) return fail("Stopped.");
    }
    if (const auto it = r.headers.find("content-length"); it != r.headers.end() && std::strtoull(it->second.c_str(), nullptr, 10) != got)
        return fail("The connection was lost.");
    return r;
}

#elif defined(GT3R_HAVE_CURL)

struct WebClient::Impl {
    CURL* curl = nullptr;
    ~Impl() { if (curl) curl_easy_cleanup(curl); }
};

namespace {
struct Call {
    WebReply* reply;
    const WebClient::Sink* sink;
    const std::atomic<bool>* cancel;
    bool stopped = false;
};
size_t on_body(char* p, size_t s, size_t n, void* user) {
    Call& c = *static_cast<Call*>(user);
    if ((c.cancel && *c.cancel) || !(*c.sink)(reinterpret_cast<const u8*>(p), s * n)) return c.stopped = true, size_t(0);
    return s * n;
}
size_t on_header(char* p, size_t s, size_t n, void* user) {
    add_header(*static_cast<Call*>(user)->reply, std::string_view(p, s * n));
    return s * n;
}
int on_progress(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    const Call& c = *static_cast<Call*>(user);
    return c.cancel && *c.cancel ? 1 : 0;
}
} // namespace

bool WebClient::available() { return true; }
WebClient::WebClient() : impl_(std::make_unique<Impl>()) {
    static const CURLcode once = curl_global_init(CURL_GLOBAL_DEFAULT);
    (void)once;
}
WebClient::~WebClient() = default;

WebReply WebClient::get(const std::string& url, const Sink& sink, const std::atomic<bool>* cancel) {
    WebReply r;
    if (!web_address_allowed(url)) return r.error = "The address is not allowed.", r;
    CURL*& c = impl_->curl;
    if (!c) c = curl_easy_init();
    if (!c) return r.error = "Could not connect.", r;
    curl_easy_reset(c); // (keeps its open connection)
    Call call{&r, &sink, cancel};
    const std::string ua = agent();
    curl_easy_setopt(c, CURLOPT_URL, url.c_str());
    curl_easy_setopt(c, CURLOPT_USERAGENT, ua.c_str());
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L); // (nothing at all for 30 s: the connection is lost)
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_body);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &call);
    curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, on_header);
    curl_easy_setopt(c, CURLOPT_HEADERDATA, &call);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &call);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    const CURLcode e = curl_easy_perform(c);
    long status = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
    r.status = int(status);
    if (e == CURLE_OK) return r;
    if (cancel && *cancel) r.error = "Cancelled.";
    else if (call.stopped) r.error = "Stopped.";
    else if (e == CURLE_COULDNT_RESOLVE_HOST || e == CURLE_COULDNT_CONNECT) r.error = "Could not connect. Check your internet connection.";
    else if (e == CURLE_OPERATION_TIMEDOUT) r.error = "The connection timed out.";
    else if (e == CURLE_PEER_FAILED_VERIFICATION || e == CURLE_SSL_CONNECT_ERROR) r.error = "The secure connection could not be checked.";
    else if (e == CURLE_PARTIAL_FILE || e == CURLE_RECV_ERROR) r.error = "The connection was lost.";
    else r.error = std::string("Could not connect: ") + curl_easy_strerror(e) + ".";
    return r;
}

#else

struct WebClient::Impl {};
bool WebClient::available() { return false; }
WebClient::WebClient() = default;
WebClient::~WebClient() = default;
WebReply WebClient::get(const std::string&, const Sink&, const std::atomic<bool>*) {
    WebReply r;
    r.error = "This version of the game cannot download.";
    return r;
}

#endif

} // namespace gt3r::net
