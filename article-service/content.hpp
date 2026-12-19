#pragma once
#include <string>

namespace lore::articles {
std::string slugFromTitle(const std::string &title);
bool validSlug(const std::string &slug);
std::string sanitizeMarkdown(const std::string &source);
}
