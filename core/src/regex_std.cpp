#include <ashlar/regex_std.h>

#include <regex>
#include <string>

namespace ashlar {

bool StdRegexEngine::search(std::string_view pattern, std::string_view text, bool& ok) {
    try {
        const std::regex re(std::string(pattern), std::regex::ECMAScript);
        ok = true;
        return std::regex_search(std::string(text), re);
    } catch (const std::regex_error&) {
        ok = false;
        return false;
    }
}

}  // namespace ashlar
