#include <ashlar/value.h>

#include <ashlar/ast.h>

#include <cmath>

namespace ashlar {

Value::Value(Array a) : data_(std::make_shared<const Array>(std::move(a))) {}
Value::Value(Object o) : data_(std::make_shared<const Object>(std::move(o))) {}
Value::Value(Element e) : data_(std::make_shared<const Element>(std::move(e))) {}
Value::Value(ActionPlan p) : data_(std::make_shared<const ActionPlan>(std::move(p))) {}
Value::Value(Binding b) : data_(std::make_shared<const Binding>(std::move(b))) {}
Value::Value(AstPtr expr) : data_(std::move(expr)) {}

const Array& Value::asArray() const { return *std::get<std::shared_ptr<const Array>>(data_); }
const Object& Value::asObject() const { return *std::get<std::shared_ptr<const Object>>(data_); }
const Element& Value::asElement() const { return *std::get<std::shared_ptr<const Element>>(data_); }
const ActionPlan& Value::asAction() const { return *std::get<std::shared_ptr<const ActionPlan>>(data_); }
const Binding& Value::asBinding() const { return *std::get<std::shared_ptr<const Binding>>(data_); }

namespace {
template <typename T, typename Storage>
const T* payloadIf(const Storage& data) noexcept {
    const auto* p = std::get_if<std::shared_ptr<const T>>(&data);
    return p ? p->get() : nullptr;
}
}  // namespace

const Array* Value::asArrayPtr() const noexcept { return payloadIf<Array>(data_); }
const Object* Value::asObjectPtr() const noexcept { return payloadIf<Object>(data_); }
const Element* Value::asElementPtr() const noexcept { return payloadIf<Element>(data_); }
const ActionPlan* Value::asActionPtr() const noexcept { return payloadIf<ActionPlan>(data_); }
const Binding* Value::asBindingPtr() const noexcept { return payloadIf<Binding>(data_); }

std::string Value::asStringOr(std::string_view fallback) const {
    const std::string* s = asStringPtr();
    return s ? *s : std::string(fallback);
}

std::string_view Value::asStringViewOr(std::string_view fallback) const noexcept {
    const std::string* s = asStringPtr();
    return s ? std::string_view(*s) : fallback;
}

double Value::asNumberOr(double fallback) const noexcept {
    const double* d = std::get_if<double>(&data_);
    return d ? *d : fallback;
}

bool Value::asBoolOr(bool fallback) const noexcept {
    const bool* b = std::get_if<bool>(&data_);
    return b ? *b : fallback;
}

const Value* Value::find(std::string_view key) const {
    return isObject() ? asObject().find(key) : nullptr;
}

bool Value::sameRef(const Value& other) const noexcept {
    if (data_.index() != other.data_.index()) return false;
    switch (kind()) {
        case Kind::Null: return true;
        case Kind::Bool: return std::get<bool>(data_) == std::get<bool>(other.data_);
        case Kind::Number: {
            // Object.is: NaN is itself, +0 and -0 differ.
            const double a = std::get<double>(data_);
            const double b = std::get<double>(other.data_);
            if (std::isnan(a) || std::isnan(b)) return std::isnan(a) && std::isnan(b);
            return a == b && std::signbit(a) == std::signbit(b);
        }
        case Kind::String: return std::get<std::string>(data_) == std::get<std::string>(other.data_);
        case Kind::Array: return &asArray() == &other.asArray();
        case Kind::Object: return &asObject() == &other.asObject();
        case Kind::Element: return &asElement() == &other.asElement();
        case Kind::Action: return &asAction() == &other.asAction();
        case Kind::Binding: return &asBinding() == &other.asBinding();
        case Kind::Expr: return asExpr() == other.asExpr();
        case Kind::Undefined: return true;
    }
    return false;
}

namespace {

bool objectsEqual(const Object& a, const Object& b) {
    if (a.size() != b.size()) return false;
    for (const auto& [key, value] : a) {
        const Value* other = b.find(key);
        if (!other || !(value == *other)) return false;
    }
    return true;
}

bool stepsEqual(const ActionStep& a, const ActionStep& b) {
    return a.kind == b.kind && a.name == b.name && a.refType == b.refType && a.text == b.text &&
           a.context == b.context && a.valueAst == b.valueAst && a.targets == b.targets &&
           objectsEqual(a.params, b.params) && a.data == b.data;
}

}  // namespace

bool operator==(const Value& a, const Value& b) {
    if (a.kind() != b.kind()) return false;
    switch (a.kind()) {
        case Kind::Null: return true;
        case Kind::Bool: return a.asBool() == b.asBool();
        case Kind::Number: return a.asNumber() == b.asNumber();
        case Kind::String: return a.asString() == b.asString();
        case Kind::Array: {
            if (a.sameRef(b)) return true;
            const Array& x = a.asArray();
            const Array& y = b.asArray();
            if (x.size() != y.size()) return false;
            for (std::size_t i = 0; i < x.size(); ++i) {
                if (!(x[i] == y[i])) return false;
            }
            return true;
        }
        case Kind::Object: return a.sameRef(b) || objectsEqual(a.asObject(), b.asObject());
        case Kind::Element: {
            if (a.sameRef(b)) return true;
            const Element& x = a.asElement();
            const Element& y = b.asElement();
            return x.typeName == y.typeName && x.statementId == y.statementId &&
                   x.componentId == y.componentId && x.partial == y.partial &&
                   x.hasDynamicProps == y.hasDynamicProps && objectsEqual(x.props, y.props);
        }
        case Kind::Action: {
            if (a.sameRef(b)) return true;
            const auto& x = a.asAction().steps;
            const auto& y = b.asAction().steps;
            if (x.size() != y.size()) return false;
            for (std::size_t i = 0; i < x.size(); ++i) {
                if (!stepsEqual(x[i], y[i])) return false;
            }
            return true;
        }
        case Kind::Binding:
            return a.asBinding().target == b.asBinding().target &&
                   a.asBinding().expr == b.asBinding().expr;
        case Kind::Expr: return a.asExpr() == b.asExpr();
        case Kind::Undefined: return true;
    }
    return false;
}

bool isArrayIndexKey(std::string_view key) noexcept {
    if (key.empty() || key.size() > 10) return false;
    if (key.size() > 1 && key[0] == '0') return false;
    std::uint64_t n = 0;
    for (char c : key) {
        if (c < '0' || c > '9') return false;
        n = n * 10 + static_cast<std::uint64_t>(c - '0');
    }
    return n < 4294967295ULL;
}

namespace {
std::uint64_t indexOf(std::string_view key) {
    std::uint64_t n = 0;
    for (char c : key) n = n * 10 + static_cast<std::uint64_t>(c - '0');
    return n;
}
}  // namespace

const Value* Object::find(std::string_view key) const {
    for (const auto& entry : entries_) {
        if (entry.first == key) return &entry.second;
    }
    return nullptr;
}

void Object::set(std::string key, Value value) {
    for (auto& entry : entries_) {
        if (entry.first == key) {
            entry.second = std::move(value);
            return;
        }
    }
    if (isArrayIndexKey(key)) {
        // Index keys come first, ascending, as in a JavaScript object.
        const std::uint64_t n = indexOf(key);
        auto it = entries_.begin();
        while (it != entries_.end() && isArrayIndexKey(it->first) && indexOf(it->first) < n) ++it;
        entries_.insert(it, Entry{std::move(key), std::move(value)});
        return;
    }
    entries_.emplace_back(std::move(key), std::move(value));
}

bool Object::erase(std::string_view key) {
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (it->first == key) {
            entries_.erase(it);
            return true;
        }
    }
    return false;
}

}  // namespace ashlar
