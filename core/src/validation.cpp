#include <ashlar/validation.h>

#include <ashlar/js.h>

#include <cmath>

namespace ashlar {

bool isEmptyValue(const Value& value) {
    switch (value.kind()) {
        case Kind::Null:
        case Kind::Undefined: return true;
        case Kind::String: return value.asString().empty();
        case Kind::Array: return value.asArray().empty();
        case Kind::Object: {
            // Form state stores { value, componentType }: the wrapped value decides.
            if (const Value* inner = value.asObject().find("value")) return isEmptyValue(*inner);
            return value.asObject().empty();
        }
        default: return false;
    }
}

bool isEmail(std::string_view s) {
    const std::size_t at = s.find('@');
    if (at == std::string_view::npos || at == 0) return false;
    if (s.find('@', at + 1) != std::string_view::npos) return false;
    std::size_t pos = 0;
    while (pos < s.size()) {
        if (js::isSpace(js::decodeUtf8(s, pos))) return false;
    }
    // The domain needs a dot with at least one character on each side.
    const std::string_view domain = s.substr(at + 1);
    for (std::size_t i = 1; i + 1 < domain.size(); ++i) {
        if (domain[i] == '.') return true;
    }
    return false;
}

namespace {

bool isAsciiAlpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c);
    return out;
}

// Host code points the URL standard forbids.
bool forbiddenHostChar(char c) {
    switch (c) {
        case '\0': case '\t': case '\n': case '\r': case ' ': case '#': case '/': case ':': case '<': case '>':
        case '?': case '@': case '[': case '\\': case ']': case '^': case '|': case '%':
            return true;
        default:
            return static_cast<unsigned char>(c) < 0x20 || c == 0x7F;
    }
}

}  // namespace

bool isAbsoluteUrl(std::string_view input) {
    // Leading and trailing C0 controls and spaces are stripped; tabs and newlines removed.
    std::string s;
    std::size_t start = 0;
    std::size_t end = input.size();
    while (start < end && static_cast<unsigned char>(input[start]) <= 0x20) ++start;
    while (end > start && static_cast<unsigned char>(input[end - 1]) <= 0x20) --end;
    for (char c : input.substr(start, end - start)) {
        if (c != '\t' && c != '\n' && c != '\r') s.push_back(c);
    }
    // scheme = ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) ":"
    if (s.empty() || !isAsciiAlpha(s[0])) return false;
    std::size_t i = 1;
    while (i < s.size() && (isAsciiAlpha(s[i]) || (s[i] >= '0' && s[i] <= '9') || s[i] == '+' || s[i] == '-' || s[i] == '.')) ++i;
    if (i >= s.size() || s[i] != ':') return false;
    const std::string scheme = lower(std::string_view(s).substr(0, i));
    std::string_view rest = std::string_view(s).substr(i + 1);
    const bool special = scheme == "http" || scheme == "https" || scheme == "ws" || scheme == "wss" || scheme == "ftp";
    if (scheme == "file" || !special) return true;
    // Special schemes need an authority with a non-empty, valid host.
    while (!rest.empty() && (rest[0] == '/' || rest[0] == '\\')) rest.remove_prefix(1);
    std::size_t authorityEnd = 0;
    while (authorityEnd < rest.size() && rest[authorityEnd] != '/' && rest[authorityEnd] != '\\' && rest[authorityEnd] != '?' &&
           rest[authorityEnd] != '#') {
        ++authorityEnd;
    }
    std::string_view authority = rest.substr(0, authorityEnd);
    if (const std::size_t atSign = authority.rfind('@'); atSign != std::string_view::npos) authority.remove_prefix(atSign + 1);
    std::string_view host = authority;
    std::string_view port;
    if (!host.empty() && host[0] == '[') {
        const std::size_t close = host.find(']');
        if (close == std::string_view::npos) return false;
        port = host.substr(close + 1);
        if (!port.empty() && port[0] != ':') return false;
        if (!port.empty()) port.remove_prefix(1);
        host = host.substr(0, close + 1);
    } else if (const std::size_t colon = host.find(':'); colon != std::string_view::npos) {
        port = host.substr(colon + 1);
        host = host.substr(0, colon);
        if (host.empty()) return false;
    }
    if (host.empty()) return false;
    if (host[0] != '[') {
        for (char c : host) {
            if (forbiddenHostChar(c)) return false;
        }
    }
    if (port.size() > 5) return false;
    long portNumber = 0;
    for (char c : port) {
        if (c < '0' || c > '9') return false;
        portNumber = portNumber * 10 + (c - '0');
    }
    return portNumber <= 65535;
}

std::vector<ValidationRule> parseStructuredRules(const Value& rules) {
    std::vector<ValidationRule> out;
    if (!rules.isObject()) return out;
    for (const auto& [key, val] : rules.asObject()) {
        if (val.isNullish() || (val.isBool() && !val.asBool())) continue;
        if (val.isBool()) out.push_back({key, Value()});
        else out.push_back({key, val});
    }
    return out;
}

std::vector<ValidationRule> parseRules(const Value& rules) {
    std::vector<ValidationRule> out;
    if (!rules.isArray()) return out;
    for (const Value& r : rules.asArray()) {
        if (!r.isString()) continue;
        const std::string& text = r.asString();
        const std::size_t colon = text.find(':');
        if (colon == std::string::npos) {
            out.push_back({text, Value()});
            continue;
        }
        std::string type = text.substr(0, colon);
        std::string raw = text.substr(colon + 1);
        const bool numericRule = type == "min" || type == "max" || type == "minLength" || type == "maxLength";
        const double n = js::stringToNumber(raw);
        out.push_back({std::move(type), numericRule && !std::isnan(n) ? Value(n) : Value(std::move(raw))});
    }
    return out;
}

namespace {

std::optional<std::string> builtin(const std::string& type, const Value& value, const Value& arg, const ValidationOptions& options) {
    const auto none = std::optional<std::string>();
    if (type == "required") {
        if (isEmptyValue(value)) return "This field is required";
        if (value.isObject() && !value.asObject().empty()) {
            // A group of checkboxes: at least one must be on.
            bool allBools = true;
            bool anyOn = false;
            for (const auto& entry : value.asObject()) {
                allBools = allBools && entry.second.isBool();
                anyOn = anyOn || (entry.second.isBool() && entry.second.asBool());
            }
            if (allBools && !anyOn) return "At least one option is required";
        }
        return none;
    }
    if (isEmptyValue(value)) return none;
    if (type == "email") {
        if (!value.isString() || !isEmail(value.asString())) return "Please enter a valid email";
        return none;
    }
    if (type == "url") {
        if (!value.isString() || !isAbsoluteUrl(value.asString())) return "Please enter a valid URL";
        return none;
    }
    if (type == "numeric") {
        if (value.isNumber() && !std::isnan(value.asNumber())) return none;
        if (value.isString() && !std::isnan(js::parseFloat(value.asString())) && !js::trim(value.asString()).empty()) return none;
        return "Must be a number";
    }
    if (type == "min" || type == "max") {
        const double n = value.isNumber() ? value.asNumber() : js::parseFloat(js::toString(value));
        if (std::isnan(n)) return none;
        const double limit = js::toNumberStrict(arg);
        if (type == "min") {
            if (n >= limit) return none;
            return "Must be at least " + js::numberToString(limit);
        }
        if (n <= limit) return none;
        return "Must be no more than " + js::numberToString(limit);
    }
    if (type == "minLength" || type == "maxLength") {
        if (!value.isString()) return none;
        const double length = static_cast<double>(js::utf16Length(value.asString()));
        const double limit = js::toNumberStrict(arg);
        if (type == "minLength") {
            if (length >= limit) return none;
            return "Must be at least " + js::numberToString(limit) + " characters";
        }
        if (length <= limit) return none;
        return "Must be no more than " + js::numberToString(limit) + " characters";
    }
    if (type == "pattern") {
        if (!value.isString() || !arg.isString() || !options.regex) return none;
        bool ok = true;
        const bool matched = options.regex->search(arg.asString(), value.asString(), ok);
        // A pattern that does not compile passes, as `new RegExp` throwing does.
        if (!ok || matched) return none;
        return "Invalid format";
    }
    return none;
}

bool isBuiltinRule(const std::string& type) {
    return type == "required" || type == "email" || type == "url" || type == "numeric" || type == "min" ||
           type == "max" || type == "minLength" || type == "maxLength" || type == "pattern";
}

}  // namespace

std::optional<std::string> validate(const Value& value, const std::vector<ValidationRule>& rules, const ValidationOptions& options) {
    for (const ValidationRule& rule : rules) {
        if (options.custom) {
            const auto it = options.custom->find(rule.type);
            if (it != options.custom->end()) {
                if (auto err = it->second(value, rule.arg)) return err;
                continue;
            }
        }
        if (!isBuiltinRule(rule.type)) continue;  // unknown rule types are skipped
        if (auto err = builtin(rule.type, value, rule.arg, options)) return err;
    }
    return std::nullopt;
}

void FormValidator::registerField(std::string name, std::vector<ValidationRule> rules, std::function<Value()> getValue) {
    fields_[std::move(name)] = Field{std::move(rules), std::move(getValue)};
}

void FormValidator::unregisterField(std::string_view name) {
    const auto it = fields_.find(name);
    if (it != fields_.end()) fields_.erase(it);
}

bool FormValidator::validateField(const std::string& name, const Value& value, const std::vector<ValidationRule>& rules) {
    std::optional<std::string> error = validate(value, rules, options_);
    const bool ok = !error;
    errors_[name] = std::move(error);
    return ok;
}

bool FormValidator::validateForm() {
    bool allValid = true;
    std::map<std::string, std::optional<std::string>> next;
    for (const auto& [name, field] : fields_) {
        Value v = field.getValue ? field.getValue() : Value();
        // Form state stores { value, componentType }: validate the value itself.
        if (v.isObject() && v.find("value") && v.find("componentType")) v = *v.find("value");
        std::optional<std::string> error = validate(v, field.rules, options_);
        if (error) allValid = false;
        next[name] = std::move(error);
    }
    errors_ = std::move(next);
    return allValid;
}

void FormValidator::clearFieldError(const std::string& name) { errors_[name] = std::nullopt; }

std::optional<std::string> FormValidator::fieldError(std::string_view name) const {
    const auto it = errors_.find(std::string(name));
    return it == errors_.end() ? std::nullopt : it->second;
}

}  // namespace ashlar
