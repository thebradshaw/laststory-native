// The Last Story — HTTPS requests (http.h).
#include "http.h"
#include <cstring>
#include <mutex>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

namespace {
std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size());
    return w;
}
std::string why(const char* what) { return std::string(what) + " failed (" + std::to_string(GetLastError()) + ")"; }
}  // namespace

int http_request(const std::string& url, const std::string& post, const std::string& user_agent, std::string& body) {
    body.clear();
    const std::wstring wurl = wide(url);
    URL_COMPONENTS u{};
    u.dwStructSize = sizeof u;
    wchar_t host[256] = {}, path[2048] = {};
    u.lpszHostName = host; u.dwHostNameLength = 255;
    u.lpszUrlPath = path; u.dwUrlPathLength = 2047;
    wchar_t extra[2048] = {};
    u.lpszExtraInfo = extra; u.dwExtraInfoLength = 2047;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &u)) { body = why("WinHttpCrackUrl"); return 0; }
    HINTERNET s = WinHttpOpen(wide(user_agent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) s = WinHttpOpen(wide(user_agent).c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) { body = why("WinHttpOpen"); return 0; }
    WinHttpSetTimeouts(s, 10000, 10000, 15000, 30000);
    int status = 0;
    HINTERNET c = WinHttpConnect(s, host, u.nPort, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, post.empty() ? L"GET" : L"POST", (std::wstring(path) + extra).c_str(), nullptr, WINHTTP_NO_REFERER,
                                         WINHTTP_DEFAULT_ACCEPT_TYPES, u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)
                    : nullptr;
    const wchar_t* form = L"Content-Type: application/x-www-form-urlencoded\r\n";
    if (!r) body = why("WinHttpOpenRequest");
    else if (!WinHttpSendRequest(r, post.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : form, post.empty() ? 0 : (DWORD)-1L,
                                 (void*)post.data(), (DWORD)post.size(), (DWORD)post.size(), 0) ||
             !WinHttpReceiveResponse(r, nullptr))
        body = why("the request");
    else {
        DWORD code = 0, n = sizeof code;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &n, WINHTTP_NO_HEADER_INDEX);
        for (;;) {
            DWORD have = 0, got = 0;
            if (!WinHttpQueryDataAvailable(r, &have) || !have) break;
            const size_t at = body.size();
            body.resize(at + have);
            if (!WinHttpReadData(r, body.data() + at, have, &got)) { body.resize(at); break; }
            body.resize(at + got);
        }
        status = (int)code;
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return status;
}

std::string http_os_name() {
    // (GetVersionEx says 8 without a manifest line for each version: the kernel's own build number says it right)
    using RtlGetVersion_t = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof v;
    if (auto f = (RtlGetVersion_t)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")) f(&v);
    if (v.dwMajorVersion == 10) return v.dwBuildNumber >= 22000 ? "Windows 11" : "Windows 10";
    return v.dwMajorVersion ? "Windows " + std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) : "Windows";
}

#else
#include <dlfcn.h>

// The few calls of libcurl's that are used, looked up when first needed (no headers of it are needed to build)
namespace {
using CURL = void;
struct curl_slist;
constexpr int CURLOPT_URL = 10002, CURLOPT_USERAGENT = 10018, CURLOPT_POSTFIELDS = 10015, CURLOPT_POSTFIELDSIZE = 60,
              CURLOPT_WRITEFUNCTION = 20011, CURLOPT_WRITEDATA = 10001, CURLOPT_TIMEOUT = 13, CURLOPT_CONNECTTIMEOUT = 78,
              CURLOPT_NOSIGNAL = 99, CURLOPT_FOLLOWLOCATION = 52, CURLINFO_RESPONSE_CODE = 0x200002;
struct Curl {
    void* lib = nullptr;
    int (*global_init)(long) = nullptr;
    CURL* (*easy_init)() = nullptr;
    int (*setopt)(CURL*, int, ...) = nullptr;
    int (*perform)(CURL*) = nullptr;
    int (*getinfo)(CURL*, int, ...) = nullptr;
    void (*cleanup)(CURL*) = nullptr;
    const char* (*strerror)(int) = nullptr;
};
const Curl& curl() {
    static Curl c;
    static std::once_flag once;
    std::call_once(once, [] {
#ifdef __APPLE__
        const char* names[] = {"/usr/lib/libcurl.4.dylib", "libcurl.4.dylib", "libcurl.dylib"};
#else
        const char* names[] = {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl.so"};
#endif
        for (const char* n : names)
            if ((c.lib = dlopen(n, RTLD_NOW | RTLD_LOCAL))) break;
        if (!c.lib) return;
        c.global_init = (int (*)(long))dlsym(c.lib, "curl_global_init");
        c.easy_init = (CURL * (*)()) dlsym(c.lib, "curl_easy_init");
        c.setopt = (int (*)(CURL*, int, ...))dlsym(c.lib, "curl_easy_setopt");
        c.perform = (int (*)(CURL*))dlsym(c.lib, "curl_easy_perform");
        c.getinfo = (int (*)(CURL*, int, ...))dlsym(c.lib, "curl_easy_getinfo");
        c.cleanup = (void (*)(CURL*))dlsym(c.lib, "curl_easy_cleanup");
        c.strerror = (const char* (*)(int))dlsym(c.lib, "curl_easy_strerror");
        if (!c.global_init || !c.easy_init || !c.setopt || !c.perform || !c.getinfo || !c.cleanup) { c.easy_init = nullptr; return; }
        c.global_init(3);                            // CURL_GLOBAL_ALL
    });
    return c;
}
size_t take(char* p, size_t size, size_t n, void* to) {
    static_cast<std::string*>(to)->append(p, size * n);
    return size * n;
}
}  // namespace

int http_request(const std::string& url, const std::string& post, const std::string& user_agent, std::string& body) {
    body.clear();
    const Curl& c = curl();
    if (!c.easy_init) { body = "libcurl was not found on this system"; return 0; }
    CURL* h = c.easy_init();
    if (!h) { body = "curl_easy_init failed"; return 0; }
    c.setopt(h, CURLOPT_URL, url.c_str());
    c.setopt(h, CURLOPT_USERAGENT, user_agent.c_str());
    c.setopt(h, CURLOPT_NOSIGNAL, 1L);
    c.setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    c.setopt(h, CURLOPT_CONNECTTIMEOUT, 10L);
    c.setopt(h, CURLOPT_TIMEOUT, 30L);
    if (!post.empty()) {
        c.setopt(h, CURLOPT_POSTFIELDSIZE, (long)post.size());
        c.setopt(h, CURLOPT_POSTFIELDS, post.c_str());
    }
    size_t (*sink)(char*, size_t, size_t, void*) = take;
    c.setopt(h, CURLOPT_WRITEFUNCTION, sink);
    c.setopt(h, CURLOPT_WRITEDATA, &body);
    long code = 0;
    const int e = c.perform(h);
    if (e == 0) c.getinfo(h, CURLINFO_RESPONSE_CODE, &code);
    else body = c.strerror ? c.strerror(e) : "the request failed";
    c.cleanup(h);
    return e == 0 ? (int)code : 0;
}

std::string http_os_name() {
#ifdef __APPLE__
    return "macOS";
#else
    return "Linux";
#endif
}
#endif
