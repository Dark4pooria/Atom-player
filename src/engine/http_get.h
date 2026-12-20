// HTTPS downloads for the updater: WinHTTP, the system's proxy, TLS 1.2 or newer. Every address, also after a
// redirect, must pass allowedUrl(). Sends nothing but the address and "User-Agent: AtomPlayer".
#pragma once
#include <windows.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace atom::update {

enum class Fetch { Done, Cancelled, Unreachable, NotFound, BadStatus, BadAddress, TooLarge, Rejected };

class HttpClient {
public:
    using Sink = std::function<bool(const uint8_t* data, size_t bytes)>;    // false ends the transfer: Rejected

    // cancel: event that ends a running get() at once. loopback: http://127.0.0.1 and nothing else (tests).
    HttpClient(HANDLE cancel, bool loopback);

    // Never hands more than maxBytes to the sink. The whole transfer, with redirects, may take this many seconds.
    Fetch get(std::string url, uint64_t maxBytes, DWORD seconds, const Sink& sink) const;
    Fetch get(const std::string& url, uint64_t maxBytes, DWORD seconds, std::string& body) const;

private:
    struct Close { void operator()(void* handle) const; };
    using Internet = std::unique_ptr<void, Close>;
    struct Transfer;
    struct Exchange { Internet connection, request; Transfer* transfer = nullptr; };   // WinHTTP frees the transfer

    Fetch open(const std::string& url, Exchange& out) const;
    Fetch wait(const Transfer& transfer, ULONGLONG deadline) const;
    Fetch exchangeHeaders(const Exchange& exchange, ULONGLONG deadline) const;
    Fetch readBody(const Exchange& exchange, uint64_t maxBytes, ULONGLONG deadline, const Sink& sink) const;

    HANDLE cancel_;
    bool loopback_;
    Internet session_;
};

}  // namespace atom::update
