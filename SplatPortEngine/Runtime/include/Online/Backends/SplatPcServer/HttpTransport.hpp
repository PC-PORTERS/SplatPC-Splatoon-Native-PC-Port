#pragma once

#include <nlohmann/json.hpp>
#include <memory>
#include <string>

namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer {

struct HttpReply {
    int Status{0};
    nlohmann::json Body = nlohmann::json::object();
    int HttpStatus{0};
    std::string Raw;
};

class HttpTransport {
public:
    virtual ~HttpTransport() = default;
    virtual HttpReply Post(const std::string& Route, const nlohmann::json& Body) = 0;
    virtual HttpReply Request(const std::string& Method, const std::string& AbsPath, const nlohmann::json* Body) {
        (void)Method;
        (void)AbsPath;
        (void)Body;
        return {};
    }
};

bool SplitUrl(const std::string& Url, std::string& BaseUrl, std::string& Path);
std::unique_ptr<HttpTransport> MakeHttpTransport(const std::string& BaseUrl, int TimeoutMs);

} // namespace SplatPortEngine::Runtime::Online::Backends::SplatPcServer
