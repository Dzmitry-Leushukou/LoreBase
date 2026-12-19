#include "shared/storage.hpp"
#include <algorithm>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace lore {
std::string Storage::signedUrl(
    const std::string &method, const std::string &key, bool external,
    const std::map<std::string, std::string> &headers
) const {
    auto endpoint = env(external ? "STORAGE_PUBLIC_ENDPOINT" : "STORAGE_ENDPOINT");
    auto schemeEnd = endpoint.find("://");
    ensure(schemeEnd != std::string::npos, 503, "storage_not_configured");
    auto host = endpoint.substr(schemeEnd + 3);
    ensure(host.find('/') == std::string::npos, 503, "invalid_storage_endpoint");
    auto now = std::time(nullptr);
    std::tm utc;
    gmtime_r(&now, &utc);
    std::ostringstream time;
    time << std::put_time(&utc, "%Y%m%dT%H%M%SZ");
    auto stamp = time.str();
    auto day = stamp.substr(0, 8);
    auto region = env("STORAGE_REGION", "us-east-1");
    auto scope = day + "/" + region + "/s3/aws4_request";
    std::map<std::string, std::string> signedHeaders = headers;
    signedHeaders["host"] = host;
    std::string headerNames, headerLines;
    for (const auto &[name, value] : signedHeaders) {
        if (!headerNames.empty())
            headerNames += ';';
        headerNames += name;
        headerLines += name + ":" + value + "\n";
    }
    std::map<std::string, std::string> parameters{
        {"X-Amz-Algorithm", "AWS4-HMAC-SHA256"},
        {"X-Amz-Credential", env("STORAGE_KEY") + "/" + scope},
        {"X-Amz-Date", stamp},
        {"X-Amz-Expires", "900"},
        {"X-Amz-SignedHeaders", headerNames}
    };
    std::string query;
    for (const auto &[name, value] : parameters) {
        if (!query.empty())
            query += '&';
        query += uriEncode(name) + "=" + uriEncode(value);
    }
    auto path = "/" + env("STORAGE_BUCKET") + "/" + uriEncode(key, true);
    auto canonical =
        method + "\n" + path + "\n" + query + "\n" + headerLines + "\n" + headerNames + "\nUNSIGNED-PAYLOAD";
    auto signingKey =
        hmac(hmac(hmac(hmac("AWS4" + env("STORAGE_SECRET"), day), region), "s3"), "aws4_request");
    auto signature =
        hex(hmac(signingKey, "AWS4-HMAC-SHA256\n" + stamp + "\n" + scope + "\n" + sha256(canonical)));
    return endpoint + path + "?" + query + "&X-Amz-Signature=" + signature;
}

Json::Value Storage::upload(const std::string &key, size_t size, const std::string &format) const {
    ensure(format == "png" || format == "jpeg" || format == "webp", 400, "unsupported_image_format");
    std::map<std::string, std::string> headers{
        {"content-length", std::to_string(size)}, {"content-type", "image/" + format}
    };
    Json::Value result;
    result["url"] = signedUrl("PUT", key, true, headers);
    result["key"] = key;
    result["public_url"] = publicUrl(key);
    result["headers"]["Content-Type"] = "image/" + format;
    result["headers"]["Content-Length"] = std::to_string(size);
    result["expires_in"] = 900;
    return result;
}

std::string Storage::publicUrl(const std::string &key) const {
    return env("STORAGE_PUBLIC_ENDPOINT") + "/" + env("STORAGE_BUCKET") + "/" + uriEncode(key, true);
}

std::string Storage::download(const std::string &key) const {
    auto response = send("GET", key);
    ensure(response->statusCode() == drogon::k200OK, 400, "uploaded_image_not_found");
    return std::string(response->body());
}

drogon::HttpResponsePtr Storage::send(
    const std::string &method, const std::string &key, const std::map<std::string, std::string> &headers,
    const std::string &body
) const {
    auto url = signedUrl(method, key, false, headers);
    auto endpoint = env("STORAGE_ENDPOINT");
    auto path = url.substr(endpoint.size());
    auto queryAt = path.find('?');
    auto client = drogon::HttpClient::newHttpClient(endpoint);
    auto request = drogon::HttpRequest::newHttpRequest();
    request->setMethod(method == "PUT" ? drogon::Put : method == "DELETE" ? drogon::Delete : drogon::Get);
    if (method == "PUT")
        request->setBody(body);
    for (const auto &[name, value] : headers) {
        if (name == "content-type")
            request->setContentTypeString(value);
        else if (name != "content-length")
            request->addHeader(name, value);
    }
    request->setPath(path.substr(0, queryAt));
    request->setParameter("X-Amz-Algorithm", "AWS4-HMAC-SHA256");
    auto query = path.substr(queryAt + 1);
    std::istringstream input(query);
    std::string item;
    while (std::getline(input, item, '&')) {
        auto equals = item.find('=');
        request->setParameter(item.substr(0, equals), drogon::utils::urlDecode(item.substr(equals + 1)));
    }
    auto [status, response] = client->sendRequest(request, 10);
    ensure(status == drogon::ReqResult::Ok && response, 503, "storage_unavailable");
    return response;
}

void Storage::put(const std::string &key, const std::string &content, const std::string &format) const {
    auto response = send(
        "PUT", key, {{"content-length", std::to_string(content.size())}, {"content-type", "image/" + format}},
        content
    );
    if (response->statusCode() != drogon::k200OK) {
        auto body = std::string(response->body());
        auto start = body.find("<Code>"), end = body.find("</Code>");
        log("error", "storage_put_rejected",
            std::to_string(response->statusCode()) + ":" +
                (start != std::string::npos && end != std::string::npos
                     ? body.substr(start + 6, end - start - 6)
                     : "unknown"));
    }
    ensure(response->statusCode() == drogon::k200OK, 503, "image_publication_failed");
}

void Storage::remove(const std::string &key) const {
    auto response = send("DELETE", key);
    ensure(
        response->statusCode() == drogon::k204NoContent || response->statusCode() == drogon::k200OK ||
            response->statusCode() == drogon::k404NotFound,
        503, "image_cleanup_failed"
    );
}
}
