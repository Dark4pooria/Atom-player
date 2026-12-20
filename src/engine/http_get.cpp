#include "engine/http_get.h"

#include <winhttp.h>

#include "core/format.h"
#include "core/release_feed.h"

namespace atom::update {

namespace {

constexpr int kMaxRedirects = 5;
constexpr int kConnectMs = 15'000, kSilenceMs = 30'000;

bool setNumber(HINTERNET handle, DWORD option, DWORD value) { return WinHttpSetOption(handle, option, &value, sizeof value); }

bool prepareSession(HINTERNET session) {
    // Windows versions without TLS 1.3 refuse the pair.
    const bool tls = setNumber(session, WINHTTP_OPTION_SECURE_PROTOCOLS, WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3) ||
                     setNumber(session, WINHTTP_OPTION_SECURE_PROTOCOLS, WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2);
    return tls && setNumber(session, WINHTTP_OPTION_REDIRECT_POLICY, WINHTTP_OPTION_REDIRECT_POLICY_NEVER) &&
           WinHttpSetTimeouts(session, kConnectMs, kConnectMs, kConnectMs, kSilenceMs);
}

DWORD statusCode(HINTERNET request) {
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, nullptr);
    return status;
}

bool isRedirect(DWORD status) {
    return status == HTTP_STATUS_MOVED || status == HTTP_STATUS_REDIRECT || status == HTTP_STATUS_REDIRECT_METHOD ||
           status == HTTP_STATUS_REDIRECT_KEEP_VERB || status == HTTP_STATUS_PERMANENT_REDIRECT;
}

std::string redirectTarget(HINTERNET request) {
    DWORD bytes = 0;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &bytes, nullptr);
    std::wstring target(bytes / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, target.data(), &bytes, nullptr)) return {};
    target.resize(bytes / sizeof(wchar_t));
    return toUtf8(target);
}

}  // namespace

// Shared with WinHTTP's threads until the request handle is closed.
struct HttpClient::Transfer {
    HANDLE changed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    DWORD error = 0, bytes = 0;
    uint8_t buffer[64 * 1024];

    ~Transfer() { if (changed) CloseHandle(changed); }

    static void CALLBACK onEvent(HINTERNET, DWORD_PTR context, DWORD event, void* info, DWORD length) {
        auto* const self = reinterpret_cast<Transfer*>(context);
        if (!self) return;
        switch (event) {
            case WINHTTP_CALLBACK_STATUS_REQUEST_ERROR: self->error = static_cast<WINHTTP_ASYNC_RESULT*>(info)->dwError; break;
            case WINHTTP_CALLBACK_STATUS_READ_COMPLETE: self->bytes = length; break;
            case WINHTTP_CALLBACK_STATUS_SENDREQUEST_COMPLETE:
            case WINHTTP_CALLBACK_STATUS_HEADERS_AVAILABLE: break;
            case WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING: delete self; return;
            default: return;
        }
        SetEvent(self->changed);
    }
};

void HttpClient::Close::operator()(void* handle) const { WinHttpCloseHandle(handle); }

HttpClient::HttpClient(HANDLE cancel, bool loopback)
    : cancel_(cancel), loopback_(loopback),
      session_(WinHttpOpen(L"AtomPlayer", loopback ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                           WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, WINHTTP_FLAG_ASYNC)) {
    if (session_ && !prepareSession(session_.get())) session_.reset();
}

Fetch HttpClient::open(const std::string& url, Exchange& out) const {
    if (!allowedUrl(url, loopback_)) return Fetch::BadAddress;
    const std::wstring address = fromUtf8(url);
    URL_COMPONENTS parts{.dwStructSize = sizeof parts};
    parts.dwHostNameLength = parts.dwUrlPathLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(address.c_str(), 0, 0, &parts)) return Fetch::BadAddress;
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    if (secure == loopback_) return Fetch::BadAddress;

    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    out.connection.reset(WinHttpConnect(session_.get(), host.c_str(), parts.nPort, 0));
    if (!out.connection) return Fetch::Unreachable;
    // The path with its query, exactly as given: signed addresses must not be rewritten.
    out.request.reset(WinHttpOpenRequest(out.connection.get(), L"GET", parts.lpszUrlPath, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                         WINHTTP_FLAG_ESCAPE_DISABLE | (secure ? WINHTTP_FLAG_SECURE : 0)));
    if (!out.request || !setNumber(out.request.get(), WINHTTP_OPTION_DISABLE_FEATURE, WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION))
        return Fetch::Unreachable;

    auto transfer = std::make_unique<Transfer>();
    auto context = reinterpret_cast<DWORD_PTR>(transfer.get());
    if (WinHttpSetStatusCallback(out.request.get(), Transfer::onEvent, WINHTTP_CALLBACK_FLAG_ALL_COMPLETIONS | WINHTTP_CALLBACK_FLAG_HANDLES, 0) ==
            WINHTTP_INVALID_STATUS_CALLBACK ||
        !WinHttpSetOption(out.request.get(), WINHTTP_OPTION_CONTEXT_VALUE, &context, sizeof context))
        return Fetch::Unreachable;
    out.transfer = transfer.release();
    return Fetch::Done;
}

Fetch HttpClient::wait(const Transfer& transfer, ULONGLONG deadline) const {
    const HANDLE events[] = {cancel_, transfer.changed};
    const ULONGLONG now = GetTickCount64();
    switch (WaitForMultipleObjects(2, events, FALSE, now < deadline ? static_cast<DWORD>(deadline - now) : 0)) {
        case WAIT_OBJECT_0: return Fetch::Cancelled;
        case WAIT_OBJECT_0 + 1: return transfer.error ? Fetch::Unreachable : Fetch::Done;
        default: return Fetch::Unreachable;              // took too long
    }
}

Fetch HttpClient::exchangeHeaders(const Exchange& exchange, ULONGLONG deadline) const {
    HINTERNET const request = exchange.request.get();
    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, reinterpret_cast<DWORD_PTR>(exchange.transfer)))
        return Fetch::Unreachable;
    if (const Fetch sent = wait(*exchange.transfer, deadline); sent != Fetch::Done) return sent;
    return WinHttpReceiveResponse(request, nullptr) ? wait(*exchange.transfer, deadline) : Fetch::Unreachable;
}

Fetch HttpClient::readBody(const Exchange& exchange, uint64_t maxBytes, ULONGLONG deadline, const Sink& sink) const {
    HINTERNET const request = exchange.request.get();
    Transfer& transfer = *exchange.transfer;
    uint64_t expected = 0, received = 0;
    DWORD size = sizeof expected;
    const bool lengthKnown = WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER64, WINHTTP_HEADER_NAME_BY_INDEX,
                                                 &expected, &size, nullptr);
    if (lengthKnown && expected > maxBytes) return Fetch::TooLarge;
    for (;;) {
        if (!WinHttpReadData(request, transfer.buffer, sizeof transfer.buffer, nullptr)) return Fetch::Unreachable;
        if (const Fetch read = wait(transfer, deadline); read != Fetch::Done) return read;
        if (transfer.bytes == 0) return lengthKnown && received != expected ? Fetch::Unreachable : Fetch::Done;
        received += transfer.bytes;
        if (received > maxBytes) return Fetch::TooLarge;
        if (!sink(transfer.buffer, transfer.bytes)) return Fetch::Rejected;
    }
}

Fetch HttpClient::get(std::string url, uint64_t maxBytes, DWORD seconds, const Sink& sink) const {
    if (!session_) return Fetch::Unreachable;
    const ULONGLONG deadline = GetTickCount64() + seconds * 1000ull;
    for (int redirects = 0; redirects <= kMaxRedirects; ++redirects) {
        Exchange exchange;
        if (const Fetch opened = open(url, exchange); opened != Fetch::Done) return opened;
        if (const Fetch answered = exchangeHeaders(exchange, deadline); answered != Fetch::Done) return answered;
        const DWORD status = statusCode(exchange.request.get());
        if (status == HTTP_STATUS_OK) return readBody(exchange, maxBytes, deadline, sink);
        if (!isRedirect(status)) return status == HTTP_STATUS_NOT_FOUND ? Fetch::NotFound : Fetch::BadStatus;
        url = redirectTarget(exchange.request.get());
    }
    return Fetch::BadAddress;
}

Fetch HttpClient::get(const std::string& url, uint64_t maxBytes, DWORD seconds, std::string& body) const {
    body.clear();
    return get(url, maxBytes, seconds, [&body](const uint8_t* data, size_t bytes) {
        body.append(reinterpret_cast<const char*>(data), bytes);
        return true;
    });
}

}  // namespace atom::update
