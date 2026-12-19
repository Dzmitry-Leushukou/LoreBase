#include "article-service/content.hpp"
#include "shared/api.hpp"
#include <unicode/translit.h>
#include <regex>
#include <sstream>

namespace lore::articles {
std::string slugFromTitle(const std::string &title) {
    UErrorCode status = U_ZERO_ERROR;
    auto transliterator = std::unique_ptr<icu::Transliterator>(
        icu::Transliterator::createInstance("Any-Latin; Latin-ASCII; Lower()", UTRANS_FORWARD, status)
    );
    ensure(U_SUCCESS(status) && transliterator, 503, "transliteration_unavailable");
    auto text = icu::UnicodeString::fromUTF8(title);
    transliterator->transliterate(text);
    std::string latin;
    text.toUTF8String(latin);
    std::string result;
    bool separator = false;
    for (unsigned char value : latin) {
        if ((value >= 'a' && value <= 'z') || (value >= '0' && value <= '9')) {
            if (separator && !result.empty() && result.size() < 120)
                result += '-';
            if (result.size() < 120)
                result += value;
            separator = false;
        } else
            separator = true;
    }
    while (!result.empty() && result.back() == '-')
        result.pop_back();
    return result;
}

bool validSlug(const std::string &slug) {
    return !slug.empty() && slug.size() <= 120 &&
           std::regex_match(slug, std::regex("[a-z0-9]+(-[a-z0-9]+)*"));
}

std::string sanitizeMarkdown(const std::string &source) {
    std::string result;
    result.reserve(source.size());
    for (char value : source) {
        if (value == '<')
            result += "&lt;";
        else
            result += value;
    }
    return result;
}
}
