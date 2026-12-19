#include "shared/security.hpp"
#include <argon2.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <array>
#include <ctime>
#include <regex>

namespace lore {
namespace {
std::string base64Url(const std::string &value) {
    std::string output(4 * ((value.size() + 2) / 3), '\0');
    auto length = EVP_EncodeBlock(
        reinterpret_cast<unsigned char *>(output.data()),
        reinterpret_cast<const unsigned char *>(value.data()), static_cast<int>(value.size())
    );
    output.resize(length);
    while (!output.empty() && output.back() == '=')
        output.pop_back();
    for (auto &c : output) {
        if (c == '+')
            c = '-';
        else if (c == '/')
            c = '_';
    }
    return output;
}

std::string decode64(std::string value) {
    ensure(
        !value.empty() && value.size() < 16384 && std::regex_match(value, std::regex("[A-Za-z0-9_-]+")), 401,
        "invalid_token"
    );
    for (auto &c : value) {
        if (c == '-')
            c = '+';
        else if (c == '_')
            c = '/';
    }
    ensure(value.size() % 4 != 1, 401, "invalid_token");
    int padding = (4 - value.size() % 4) % 4;
    value.append(padding, '=');
    std::string output(value.size(), '\0');
    auto length = EVP_DecodeBlock(
        reinterpret_cast<unsigned char *>(output.data()),
        reinterpret_cast<const unsigned char *>(value.data()), static_cast<int>(value.size())
    );
    ensure(length >= padding, 401, "invalid_token");
    output.resize(length - padding);
    return output;
}

std::string signingSecret() {
    auto secret = env("JWT_SECRET");
    ensure(secret.size() >= 32, 503, "jwt_secret_not_configured");
    return secret;
}
}

std::string hex(const std::string &value) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);
    for (unsigned char byte : value) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

std::string randomToken() {
    std::array<unsigned char, 32> bytes;
    ensure(RAND_bytes(bytes.data(), bytes.size()) == 1, 503, "entropy_unavailable");
    return hex(std::string(reinterpret_cast<char *>(bytes.data()), bytes.size()));
}

std::string sha256(const std::string &value) {
    std::array<unsigned char, EVP_MAX_MD_SIZE> bytes;
    unsigned length;
    ensure(
        EVP_Digest(value.data(), value.size(), bytes.data(), &length, EVP_sha256(), nullptr) == 1, 503,
        "digest_failed"
    );
    return hex(std::string(reinterpret_cast<char *>(bytes.data()), length));
}

std::string hmac(const std::string &key, const std::string &value) {
    std::array<unsigned char, EVP_MAX_MD_SIZE> bytes;
    unsigned length;
    ensure(
        HMAC(
            EVP_sha256(), key.data(), static_cast<int>(key.size()),
            reinterpret_cast<const unsigned char *>(value.data()), value.size(), bytes.data(), &length
        ),
        503, "signature_failed"
    );
    return std::string(reinterpret_cast<char *>(bytes.data()), length);
}

std::string uriEncode(const std::string &value, bool preserveSlash) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string output;
    for (unsigned char c : value) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
            c == '_' || c == '.' || c == '~' || (preserveSlash && c == '/'))
            output += static_cast<char>(c);
        else {
            output += '%';
            output += digits[c >> 4];
            output += digits[c & 15];
        }
    }
    return output;
}

std::string passwordHash(const std::string &password) {
    std::array<unsigned char, 16> salt;
    ensure(RAND_bytes(salt.data(), salt.size()) == 1, 503, "entropy_unavailable");
    std::array<char, 512> output;
    ensure(
        argon2id_hash_encoded(
            3, 65536, 1, password.data(), password.size(), salt.data(), salt.size(), 32, output.data(),
            output.size()
        ) == ARGON2_OK,
        503, "password_hash_failed"
    );
    return output.data();
}

bool passwordMatches(const std::string &password, const std::string &encoded) {
    return argon2id_verify(encoded.c_str(), password.data(), password.size()) == ARGON2_OK;
}

std::string issueAccessToken(const Identity &identity) {
    Json::Value header;
    header["alg"] = "HS256";
    header["typ"] = "JWT";
    Json::Value claims;
    auto now = static_cast<Json::Int64>(std::time(nullptr));
    claims["sub"] = identity.id;
    claims["role"] = identity.role;
    claims["permissions"] = identity.permissions;
    claims["epoch"] = identity.epoch;
    claims["iat"] = now;
    claims["exp"] = now + 900;
    claims["iss"] = env("JWT_ISSUER", "lore-base");
    claims["aud"] = env("JWT_AUDIENCE", "lore-base-web");
    auto content = base64Url(compactJson(header)) + "." + base64Url(compactJson(claims));
    return content + "." + base64Url(hmac(signingSecret(), content));
}

Identity verifyAccessToken(const std::string &token) {
    try {
        auto first = token.find('.');
        auto last = token.rfind('.');
        ensure(first != std::string::npos && first != last && token.size() < 16384, 401, "invalid_token");
        auto content = token.substr(0, last);
        auto actual = decode64(token.substr(last + 1));
        auto expected = hmac(signingSecret(), content);
        ensure(
            actual.size() == expected.size() &&
                CRYPTO_memcmp(actual.data(), expected.data(), expected.size()) == 0,
            401, "invalid_token"
        );
        auto header = parseJson(decode64(token.substr(0, first)));
        ensure(header["alg"] == "HS256" && header["typ"] == "JWT", 401, "invalid_token");
        auto claims = parseJson(decode64(token.substr(first + 1, last - first - 1)));
        auto now = static_cast<Json::Int64>(std::time(nullptr));
        ensure(
            claims["sub"].isString() && claims["role"].isString() && claims["permissions"].isArray() &&
                claims["epoch"].isInt() && claims["iat"].isInt64() && claims["exp"].isInt64(),
            401, "invalid_token"
        );
        ensure(
            claims["iss"] == env("JWT_ISSUER", "lore-base") &&
                claims["aud"] == env("JWT_AUDIENCE", "lore-base-web"),
            401, "invalid_token"
        );
        ensure(
            claims["exp"].asInt64() > now && claims["iat"].asInt64() >= 0 &&
                claims["iat"].asInt64() <= now + 30 && claims["exp"].asInt64() > claims["iat"].asInt64() &&
                claims["exp"].asInt64() - claims["iat"].asInt64() <= 900,
            401, "token_expired"
        );
        ensure(
            roleRank(claims["role"].asString()) > 0 && !claims["sub"].asString().empty(), 401, "invalid_token"
        );
        for (const auto &permission : claims["permissions"])
            ensure(permission.isString(), 401, "invalid_token");
        return {
            claims["sub"].asString(), claims["role"].asString(), claims["permissions"],
            claims["epoch"].asInt(), claims["exp"].asInt64()
        };
    } catch (const ApiError &error) {
        if (error.status == 503)
            throw;
        throw ApiError(401, error.what());
    } catch (const std::exception &) {
        throw ApiError(401, "invalid_token");
    }
}

std::string imageFormat(const std::string &content) {
    if (content.size() >= 24 && content.compare(0, 8, std::string("\x89PNG\r\n\x1a\n", 8)) == 0 &&
        content.compare(12, 4, "IHDR") == 0)
        return "png";
    if (content.size() >= 4 && static_cast<unsigned char>(content[0]) == 0xff &&
        static_cast<unsigned char>(content[1]) == 0xd8 && static_cast<unsigned char>(content[2]) == 0xff &&
        static_cast<unsigned char>(content[content.size() - 2]) == 0xff &&
        static_cast<unsigned char>(content.back()) == 0xd9)
        return "jpeg";
    if (content.size() >= 16 && content.compare(0, 4, "RIFF") == 0 && content.compare(8, 4, "WEBP") == 0 &&
        (content.compare(12, 4, "VP8 ") == 0 || content.compare(12, 4, "VP8L") == 0 ||
         content.compare(12, 4, "VP8X") == 0))
        return "webp";
    return "";
}
}
