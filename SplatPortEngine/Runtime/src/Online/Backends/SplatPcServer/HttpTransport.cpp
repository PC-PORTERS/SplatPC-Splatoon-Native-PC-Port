#include "Online/Backends/SplatPcServer/HttpTransport.hpp"

#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <curl/curl.h>
#endif

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

bool SplitUrl(const std::string& Url, std::string& BaseUrl, std::string& Path) {
    const size_t SchemeEnd = Url.find("://");
    if (SchemeEnd == std::string::npos) return false;
    const std::string Scheme = Url.substr(0, SchemeEnd);
    if (Scheme != "https" && Scheme != "http") return false;
    const size_t AuthStart = SchemeEnd + 3;
    const size_t Slash = Url.find('/', AuthStart);
    if (Slash == AuthStart || (Slash == std::string::npos && AuthStart >= Url.size())) return false;
    if (Slash == std::string::npos) {
        BaseUrl = Url;
        Path = "/";
    } else {
        BaseUrl = Url.substr(0, Slash);
        Path = Url.substr(Slash);
    }
    return true;
}

namespace HttpDetail {

static HttpReply ParseJsonReply(int Status, const std::string& Text) {
    HttpReply Reply;
    const bool Ok = Status >= 200 && Status < 300;
    nlohmann::json Parsed = nlohmann::json::parse(Text.empty() ? std::string("{}") : Text, nullptr, false);
    if (Parsed.is_discarded()) {
        if (Ok) return Reply;
        Parsed = nlohmann::json::object();
    }
    Reply.Status = Status;
    Reply.Body = Parsed.is_object() ? Parsed : nlohmann::json::object();
    return Reply;
}

#if defined(_WIN32)
static std::wstring Widen(const std::string& Text) {
    if (Text.empty()) return {};
    const int N = MultiByteToWideChar(CP_UTF8, 0, Text.data(), int(Text.size()), nullptr, 0);
    std::wstring Out(size_t(N), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, Text.data(), int(Text.size()), Out.data(), N);
    return Out;
}

struct WinHandle {
    HINTERNET H{nullptr};
    ~WinHandle() {
        if (H) WinHttpCloseHandle(H);
    }
};

class WinHttpTransport final : public HttpTransport {
public:
    WinHttpTransport(std::wstring Host, INTERNET_PORT Port, bool Secure, std::wstring Prefix, int TimeoutMs)
        : Host_(std::move(Host)), Port_(Port), Secure_(Secure), Prefix_(std::move(Prefix)) {
        Session_.H = WinHttpOpen(L"SplatoonPort-Online/1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                 WINHTTP_NO_PROXY_BYPASS, 0);
        if (!Session_.H) return;
        WinHttpSetTimeouts(Session_.H, TimeoutMs, TimeoutMs, TimeoutMs, TimeoutMs);
        DWORD Never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(Session_.H, WINHTTP_OPTION_REDIRECT_POLICY, &Never, sizeof(Never));
    }
    HttpReply Post(const std::string& Route, const nlohmann::json& Body) override {
        return Send("POST", Prefix_ + L"/social/" + Widen(Route), &Body);
    }
    HttpReply Request(const std::string& Method, const std::string& AbsPath, const nlohmann::json* Body) override {
        const std::string Norm = AbsPath.empty() || AbsPath[0] != '/' ? "/" + AbsPath : AbsPath;
        return Send(Method, Widen(Norm), Body);
    }

private:
    HttpReply Send(const std::string& Method, const std::wstring& FullPath, const nlohmann::json* Body) {
        HttpReply Reply;
        if (!Session_.H) return Reply;
        WinHandle Conn{WinHttpConnect(Session_.H, Host_.c_str(), Port_, 0)};
        if (!Conn.H) return Reply;
        WinHandle Req{WinHttpOpenRequest(Conn.H, Widen(Method).c_str(), FullPath.c_str(), nullptr, WINHTTP_NO_REFERER,
                                         WINHTTP_DEFAULT_ACCEPT_TYPES, Secure_ ? WINHTTP_FLAG_SECURE : 0)};
        if (!Req.H) return Reply;
        const std::string Payload = Body ? Body->dump() : std::string();
        const wchar_t* Headers = Body ? L"Content-Type: application/json\r\n" : WINHTTP_NO_ADDITIONAL_HEADERS;
        if (!WinHttpSendRequest(Req.H, Headers, Body ? DWORD(-1L) : 0,
                                Body ? const_cast<char*>(Payload.data()) : nullptr, DWORD(Payload.size()),
                                DWORD(Payload.size()), 0) ||
            !WinHttpReceiveResponse(Req.H, nullptr)) {
            return Reply;
        }
        DWORD Status = 0, Size = sizeof(Status);
        if (!WinHttpQueryHeaders(Req.H, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &Status, &Size, WINHTTP_NO_HEADER_INDEX)) {
            return Reply;
        }
        std::string Text;
        for (DWORD Avail = 0; WinHttpQueryDataAvailable(Req.H, &Avail) && Avail;) {
            std::vector<char> Chunk(Avail);
            DWORD Read = 0;
            if (!WinHttpReadData(Req.H, Chunk.data(), Avail, &Read) || !Read) break;
            Text.append(Chunk.data(), Read);
            if (Text.size() > (1u << 20)) return Reply;
        }
        Reply = ParseJsonReply(int(Status), Text);
        Reply.HttpStatus = int(Status);
        Reply.Raw = std::move(Text);
        return Reply;
    }
    WinHandle Session_;
    std::wstring Host_;
    INTERNET_PORT Port_{0};
    bool Secure_{false};
    std::wstring Prefix_;
};
#else
static size_t CurlWriteCb(char* Ptr, size_t Size, size_t Nmemb, void* UserData) {
    const size_t Total = Size * Nmemb;
    auto* Out = static_cast<std::string*>(UserData);
    if (Out->size() + Total > (1u << 20)) return 0;
    Out->append(Ptr, Total);
    return Total;
}

class CurlTransport final : public HttpTransport {
public:
    CurlTransport(std::string BaseUrl, int TimeoutMs) : Base_(std::move(BaseUrl)), TimeoutMs_(TimeoutMs) {
        while (!Base_.empty() && Base_.back() == '/') Base_.pop_back();
        std::string Root, Path;
        if (SplitUrl(Base_, Root, Path)) {
            Origin_ = Root;
            Prefix_ = Path == "/" ? std::string() : Path;
        }
    }
    HttpReply Post(const std::string& Route, const nlohmann::json& Body) override {
        return Send("POST", Origin_ + Prefix_ + "/social/" + Route, &Body);
    }
    HttpReply Request(const std::string& Method, const std::string& AbsPath, const nlohmann::json* Body) override {
        const std::string Norm = AbsPath.empty() || AbsPath[0] != '/' ? "/" + AbsPath : AbsPath;
        return Send(Method, Origin_ + Norm, Body);
    }

private:
    HttpReply Send(const std::string& Method, const std::string& Url, const nlohmann::json* Body) {
        HttpReply Reply;
        if (Origin_.empty()) return Reply;
        CURL* Curl = curl_easy_init();
        if (!Curl) return Reply;
        struct curl_slist* Headers = nullptr;
        std::string Response, Payload;
        curl_easy_setopt(Curl, CURLOPT_URL, Url.c_str());
        curl_easy_setopt(Curl, CURLOPT_FOLLOWLOCATION, 0L);
        curl_easy_setopt(Curl, CURLOPT_TIMEOUT_MS, long(TimeoutMs_));
        curl_easy_setopt(Curl, CURLOPT_CONNECTTIMEOUT_MS, long(TimeoutMs_));
        curl_easy_setopt(Curl, CURLOPT_USERAGENT, "SplatoonPort-Online/1");
        curl_easy_setopt(Curl, CURLOPT_WRITEFUNCTION, CurlWriteCb);
        curl_easy_setopt(Curl, CURLOPT_WRITEDATA, &Response);
        if (Method == "POST") {
            curl_easy_setopt(Curl, CURLOPT_POST, 1L);
            if (Body) {
                Payload = Body->dump();
                Headers = curl_slist_append(Headers, "Content-Type: application/json");
                curl_easy_setopt(Curl, CURLOPT_HTTPHEADER, Headers);
                curl_easy_setopt(Curl, CURLOPT_POSTFIELDS, Payload.data());
                curl_easy_setopt(Curl, CURLOPT_POSTFIELDSIZE, long(Payload.size()));
            } else {
                curl_easy_setopt(Curl, CURLOPT_POSTFIELDS, "");
                curl_easy_setopt(Curl, CURLOPT_POSTFIELDSIZE, 0L);
            }
        } else if (Method != "GET") {
            curl_easy_setopt(Curl, CURLOPT_CUSTOMREQUEST, Method.c_str());
        }
        const CURLcode Res = curl_easy_perform(Curl);
        long Status = 0;
        if (Res == CURLE_OK) curl_easy_getinfo(Curl, CURLINFO_RESPONSE_CODE, &Status);
        if (Headers) curl_slist_free_all(Headers);
        curl_easy_cleanup(Curl);
        if (Res != CURLE_OK || Status <= 0) return Reply;
        Reply = ParseJsonReply(int(Status), Response);
        Reply.HttpStatus = int(Status);
        Reply.Raw = std::move(Response);
        return Reply;
    }
    std::string Base_, Origin_, Prefix_;
    int TimeoutMs_{6000};
};
#endif

} // namespace HttpDetail

std::unique_ptr<HttpTransport> MakeHttpTransport(const std::string& BaseUrl, int TimeoutMs) {
#if defined(_WIN32)
    const std::wstring Url = HttpDetail::Widen(BaseUrl);
    URL_COMPONENTS Parts{};
    Parts.dwStructSize = sizeof(Parts);
    wchar_t Host[256]{}, Path[1024]{};
    Parts.lpszHostName = Host;
    Parts.dwHostNameLength = 256;
    Parts.lpszUrlPath = Path;
    Parts.dwUrlPathLength = 1024;
    if (!WinHttpCrackUrl(Url.c_str(), DWORD(Url.size()), 0, &Parts)) return nullptr;
    const bool Secure = Parts.nScheme == INTERNET_SCHEME_HTTPS;
    if (!Secure && Parts.nScheme != INTERNET_SCHEME_HTTP) return nullptr;
    return std::make_unique<HttpDetail::WinHttpTransport>(std::wstring(Host, Parts.dwHostNameLength), Parts.nPort,
                                                          Secure, std::wstring(Path, Parts.dwUrlPathLength), TimeoutMs);
#else
    std::string Root, Path;
    if (!SplitUrl(BaseUrl, Root, Path)) return nullptr;
    return std::make_unique<HttpDetail::CurlTransport>(BaseUrl, TimeoutMs);
#endif
}

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
