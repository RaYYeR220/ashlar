// `String.prototype.localeCompare` without ICU.
//
// Node.js compares with ICU's root collation. This file approximates it with three levels,
// compared in order over the whole string, the way the Unicode Collation Algorithm does:
//
//   1. primary   - the base character: whitespace < punctuation and symbols < digits <
//                  Latin letters (a..z, accents folded onto their base letter) < Greek <
//                  Cyrillic < everything else by code point
//   2. secondary - accents: none < acute < grave < breve < circumflex < caron < ring <
//                  diaeresis < double acute < tilde < dot < cedilla < ogonek < macron < stroke
//   3. tertiary  - case: lowercase before uppercase
//
// ASCII punctuation follows ICU root order: _ - , ; : ! ? . ' " ( ) [ ] { } @ * / \ & # % ` ^
// + < = > | ~ $. Precomposed Latin-1 and Latin Extended-A letters decompose to base letter plus
// accent, combining marks (U+0300..U+036F) add an accent, ß/æ/œ/ĳ expand to two letters, and
// fullwidth ASCII folds onto ASCII. Control characters are ignored. Strings equal on all three
// levels compare as 0. Numbers are not compared numerically (ICU root does not either).

#include <ashlar/js.h>

#include <cstdint>
#include <string_view>
#include <vector>

namespace ashlar::js {
namespace {

struct CollationElement {
    std::uint32_t primary;
    std::uint16_t secondary;
    std::uint8_t tertiary;
};

constexpr std::uint32_t kSpaceGroup = 0x100;
constexpr std::uint32_t kPunctGroup = 0x200;
constexpr std::uint32_t kSymbolGroup = 0x400;
constexpr std::uint32_t kDigitGroup = 0x30000;
constexpr std::uint32_t kLatinGroup = 0x31000;
constexpr std::uint32_t kGreekGroup = 0x32000;
constexpr std::uint32_t kCyrillicGroup = 0x33000;
constexpr std::uint32_t kOtherGroup = 0x40000;

constexpr std::string_view kAsciiPunctuation = "_-,;:!?.'\"()[]{}@*/\\&#%`^+<=>|~$";

// Accent codes used by the decomposition tables, in secondary order.
constexpr std::string_view kAccentOrder = "agbcvrdhtoskmx";

std::uint16_t accentWeight(char code) {
    const std::size_t at = kAccentOrder.find(code);
    return at == std::string_view::npos ? 0 : static_cast<std::uint16_t>(at + 1);
}

// Explicit table for U+0100..U+017F (two chars per code point: base with case, accent).
constexpr const char* kExtA[128] = {
    "Am", "am", "Ab", "ab", "Ak", "ak", "Ca", "ca", "Cc", "cc", "Co", "co", "Cv", "cv", "Dv", "dv",
    "Dx", "dx", "Em", "em", "Eb", "eb", "Eo", "eo", "Ek", "ek", "Ev", "ev", "Gc", "gc", "Gb", "gb",
    "Go", "go", "Gs", "gs", "Hc", "hc", "Hx", "hx", "It", "it", "Im", "im", "Ib", "ib", "Ik", "ik",
    "Io", "ix", "",   "",   "Jc", "jc", "Ks", "ks", "kx", "La", "la", "Ls", "ls", "Lv", "lv", "Lo",
    "lo", "Lx", "lx", "Na", "na", "Ns", "ns", "Nv", "nv", "nx", "Nx", "nx", "Om", "om", "Ob", "ob",
    "Oh", "oh", "",   "",   "Ra", "ra", "Rs", "rs", "Rv", "rv", "Sa", "sa", "Sc", "sc", "Ss", "ss",
    "Sv", "sv", "Ts", "ts", "Tv", "tv", "Tx", "tx", "Ut", "ut", "Um", "um", "Ub", "ub", "Ur", "ur",
    "Uh", "uh", "Uk", "uk", "Wc", "wc", "Yc", "yc", "Yd", "Za", "za", "Zo", "zo", "Zv", "zv", "sx",
};

// Explicit table for U+00C0..U+00FF.
constexpr const char* kLatin1Table[64] = {
    "Ag", "Aa", "Ac", "At", "Ad", "Ar", "",   "Cs", "Eg", "Ea", "Ec", "Ed", "Ig", "Ia", "Ic", "Id",
    "Dx", "Nt", "Og", "Oa", "Oc", "Ot", "Od", "#",  "Ox", "Ug", "Ua", "Uc", "Ud", "Ya", "Tz", "",
    "ag", "aa", "ac", "at", "ad", "ar", "",   "cs", "eg", "ea", "ec", "ed", "ig", "ia", "ic", "id",
    "dx", "nt", "og", "oa", "oc", "ot", "od", "#",  "ox", "ug", "ua", "uc", "ud", "ya", "tz", "yd",
};

void pushLetter(std::vector<CollationElement>& out, char base, bool upper, char accent) {
    out.push_back({kLatinGroup + static_cast<std::uint32_t>(base - 'a') * 4, 0,
                   static_cast<std::uint8_t>(upper ? 1 : 0)});
    if (accent) out.push_back({0, accentWeight(accent), 0});
}

void pushTableLetter(std::vector<CollationElement>& out, const char* entry) {
    const char b = entry[0];
    const bool upper = b >= 'A' && b <= 'Z';
    const char base = upper ? static_cast<char>(b - 'A' + 'a') : b;
    // 'z' accent on T marks thorn, which ICU sorts after z.
    if (entry[1] == 'z') {
        out.push_back({kLatinGroup + 26 * 4, 0, static_cast<std::uint8_t>(upper ? 1 : 0)});
        return;
    }
    pushLetter(out, base, upper, entry[1]);
}

void pushExpansion(std::vector<CollationElement>& out, char first, char second, bool upper) {
    pushLetter(out, first, upper, 0);
    out.push_back({0, accentWeight('x'), 0});
    pushLetter(out, second, upper, 0);
}

std::uint16_t combiningWeight(char32_t c) {
    switch (c) {
        case 0x0300: return accentWeight('g');
        case 0x0301: return accentWeight('a');
        case 0x0302: return accentWeight('c');
        case 0x0303: return accentWeight('t');
        case 0x0304: return accentWeight('m');
        case 0x0306: return accentWeight('b');
        case 0x0307: return accentWeight('o');
        case 0x0308: return accentWeight('d');
        case 0x030A: return accentWeight('r');
        case 0x030B: return accentWeight('h');
        case 0x030C: return accentWeight('v');
        case 0x0327: return accentWeight('s');
        case 0x0328: return accentWeight('k');
        default: return static_cast<std::uint16_t>(32 + (c - 0x0300));
    }
}

bool isIgnorable(char32_t c) {
    return (c < 0x09) || (c >= 0x0E && c < 0x20) || (c >= 0x7F && c < 0x85) || (c > 0x85 && c < 0xA0) ||
           c == 0xAD || (c >= 0x200B && c <= 0x200F) || c == 0x2060 || c == 0xFEFF;
}

bool isSymbolRange(char32_t c) {
    return (c >= 0xA1 && c <= 0xBF) || c == 0xD7 || c == 0xF7 || (c >= 0x2010 && c <= 0x2BFF) ||
           (c >= 0x3001 && c <= 0x303F) || (c >= 0x1F000 && c <= 0x1FAFF);
}

void appendElements(std::vector<CollationElement>& out, char32_t c) {
    if (c >= 0xFF01 && c <= 0xFF5E) {
        // Fullwidth ASCII: the ASCII character, set apart at the tertiary level.
        const std::size_t before = out.size();
        appendElements(out, c - 0xFF01 + 0x21);
        for (std::size_t i = before; i < out.size(); ++i) out[i].tertiary = static_cast<std::uint8_t>(out[i].tertiary + 2);
        return;
    }
    if (isIgnorable(c)) return;
    if (c >= 0x0300 && c <= 0x036F) {
        out.push_back({0, combiningWeight(c), 0});
        return;
    }
    if (c == 0x09 || c == 0x0A || c == 0x0B || c == 0x0C || c == 0x0D) {
        out.push_back({kSpaceGroup + static_cast<std::uint32_t>(c), 0, 0});
        return;
    }
    if (c == 0x85 || c == 0x2028 || c == 0x2029) {
        out.push_back({kSpaceGroup + 0x0E + (c == 0x85 ? 0 : c - 0x2027), 0, 0});
        return;
    }
    if (c == 0x20) {
        out.push_back({kSpaceGroup + 0x20, 0, 0});
        return;
    }
    if (isSpace(c)) {
        out.push_back({kSpaceGroup + 0x20, 0, 1});
        return;
    }
    if (c < 0x80) {
        const char ch = static_cast<char>(c);
        if (ch >= '0' && ch <= '9') {
            out.push_back({kDigitGroup + static_cast<std::uint32_t>(ch - '0'), 0, 0});
            return;
        }
        if (ch >= 'a' && ch <= 'z') {
            pushLetter(out, ch, false, 0);
            return;
        }
        if (ch >= 'A' && ch <= 'Z') {
            pushLetter(out, static_cast<char>(ch - 'A' + 'a'), true, 0);
            return;
        }
        const std::size_t rank = kAsciiPunctuation.find(ch);
        out.push_back({kPunctGroup + static_cast<std::uint32_t>(rank == std::string_view::npos ? 0x7F : rank), 0, 0});
        return;
    }
    if (c >= 0xC0 && c <= 0xFF) {
        const char* entry = kLatin1Table[c - 0xC0];
        if (c == 0xC6) return pushExpansion(out, 'a', 'e', true);
        if (c == 0xE6) return pushExpansion(out, 'a', 'e', false);
        if (c == 0xDF) return pushExpansion(out, 's', 's', false);
        if (entry[0] == '#') {
            out.push_back({kSymbolGroup + static_cast<std::uint32_t>(c), 0, 0});
            return;
        }
        return pushTableLetter(out, entry);
    }
    if (c >= 0x100 && c <= 0x17F) {
        if (c == 0x132) return pushExpansion(out, 'i', 'j', true);
        if (c == 0x133) return pushExpansion(out, 'i', 'j', false);
        if (c == 0x152) return pushExpansion(out, 'o', 'e', true);
        if (c == 0x153) return pushExpansion(out, 'o', 'e', false);
        return pushTableLetter(out, kExtA[c - 0x100]);
    }
    if (c >= 0x391 && c <= 0x3A9) {
        out.push_back({kGreekGroup + static_cast<std::uint32_t>(c + 0x20 - 0x370), 0, 1});
        return;
    }
    if (c >= 0x370 && c <= 0x3FF) {
        out.push_back({kGreekGroup + static_cast<std::uint32_t>(c - 0x370), 0, 0});
        return;
    }
    if (c >= 0x400 && c <= 0x40F) {
        out.push_back({kCyrillicGroup + static_cast<std::uint32_t>(c + 0x50 - 0x400), 0, 1});
        return;
    }
    if (c >= 0x410 && c <= 0x42F) {
        out.push_back({kCyrillicGroup + static_cast<std::uint32_t>(c + 0x20 - 0x400), 0, 1});
        return;
    }
    if (c >= 0x430 && c <= 0x4FF) {
        out.push_back({kCyrillicGroup + static_cast<std::uint32_t>(c - 0x400), 0, 0});
        return;
    }
    if (isSymbolRange(c)) {
        out.push_back({kSymbolGroup + static_cast<std::uint32_t>(c), 0, 0});
        return;
    }
    out.push_back({kOtherGroup + static_cast<std::uint32_t>(c), 0, 0});
}

std::vector<CollationElement> collationElements(std::string_view s) {
    std::vector<CollationElement> out;
    out.reserve(s.size());
    std::size_t pos = 0;
    while (pos < s.size()) appendElements(out, decodeUtf8(s, pos));
    return out;
}

template <typename Key>
int compareLevel(const std::vector<CollationElement>& a, const std::vector<CollationElement>& b, Key key, bool skipZero) {
    std::size_t i = 0;
    std::size_t j = 0;
    for (;;) {
        while (skipZero && i < a.size() && key(a[i]) == 0) ++i;
        while (skipZero && j < b.size() && key(b[j]) == 0) ++j;
        if (i == a.size() || j == b.size()) {
            if (i == a.size() && j == b.size()) return 0;
            return i == a.size() ? -1 : 1;
        }
        const auto x = key(a[i]);
        const auto y = key(b[j]);
        if (x != y) return x < y ? -1 : 1;
        ++i;
        ++j;
    }
}

}  // namespace

int localeCompare(std::string_view a, std::string_view b) {
    if (a == b) return 0;
    const auto x = collationElements(a);
    const auto y = collationElements(b);
    if (int r = compareLevel(x, y, [](const CollationElement& e) { return e.primary; }, true)) return r;
    if (int r = compareLevel(x, y, [](const CollationElement& e) { return e.secondary; }, false)) return r;
    return compareLevel(x, y, [](const CollationElement& e) { return e.tertiary; }, false);
}

}  // namespace ashlar::js
