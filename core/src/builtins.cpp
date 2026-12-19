#include "builtins.h"

#include <ashlar/js.h>
#include <ashlar/json.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <vector>

namespace ashlar::detail {

namespace {
std::size_t indexValue(std::string_view key) {
    std::size_t n = 0;
    for (char c : key) n = n * 10 + static_cast<std::size_t>(c - '0');
    return n;
}
}  // namespace

Value propertyOf(const Value& v, std::string_view key) {
    if (v.isObject()) {
        const Value* found = v.asObject().find(key);
        return found ? *found : Value::undefined();
    }
    if (v.isArray()) {
        const Array& a = v.asArray();
        if (key == "length") return Value(static_cast<double>(a.size()));
        if (isArrayIndexKey(key)) {
            const std::size_t i = indexValue(key);
            return i < a.size() ? a[i] : Value::undefined();
        }
        return Value::undefined();
    }
    if (v.isString()) {
        if (key == "length") return Value(static_cast<double>(js::utf16Length(v.asString())));
        if (isArrayIndexKey(key)) {
            std::string ch;
            if (js::utf16At(v.asString(), indexValue(key), ch)) return Value(std::move(ch));
        }
        return Value::undefined();
    }
    // A component instance, plan or binding reads as the object lang-core gives it.
    if (v.isElement() || v.isAction() || v.isBinding() || v.isExpr()) return propertyOf(json::shape(v), key);
    return Value::undefined();
}

namespace {

Value arg(const Object& args, std::string_view name) {
    const Value* v = args.find(name);
    return v ? *v : Value();
}

// Field path on an element; dot paths walk nested objects ("customer.name").
Value resolveField(const Value& obj, std::string_view path) {
    if (path.empty() || obj.isNullish()) return Value::undefined();
    if (path.find('.') == std::string_view::npos) return propertyOf(obj, path);
    Value cur = obj;
    std::size_t start = 0;
    for (;;) {
        if (cur.isNullish()) return Value::undefined();
        const std::size_t dot = path.find('.', start);
        cur = propertyOf(cur, path.substr(start, dot == std::string_view::npos ? std::string_view::npos : dot - start));
        if (dot == std::string_view::npos) return cur;
        start = dot + 1;
    }
}

double jsMin(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
    if (a == b) return std::signbit(a) ? a : b;
    return a < b ? a : b;
}

double jsMax(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
    if (a == b) return std::signbit(a) ? b : a;
    return a > b ? a : b;
}

double sumOf(const Array& a) {
    double total = 0;
    for (const Value& v : a) total += js::toNumber(v);
    return total;
}

// A number, or each element of a list (nested lists too), through `fn`.
Value elementwise(const Value& v, const std::function<double(double)>& fn) {
    if (v.isArray()) {
        Array out;
        out.reserve(v.asArray().size());
        for (const Value& item : v.asArray()) out.push_back(elementwise(item, fn));
        return Value(std::move(out));
    }
    return Value(fn(js::toNumber(v)));
}

using Comparator = std::function<double(const Value&, const Value&)>;

// Array.prototype.sort as V8 runs it: binary insertion sort after the first natural run for
// short arrays (V8's TimSort does exactly this below 64 elements), so even a comparator that
// is not a consistent order (mixed numbers and text) gives V8's result. A NaN comparison is 0.
void v8Sort(std::vector<Value>& work, const Comparator& compareRaw) {
    const std::size_t n = work.size();
    if (n < 2) return;
    const auto compare = [&](const Value& a, const Value& b) {
        const double r = compareRaw(a, b);
        return std::isnan(r) ? 0.0 : r;
    };
    if (n >= 64) {
        std::stable_sort(work.begin(), work.end(), [&](const Value& a, const Value& b) { return compare(a, b) < 0; });
        return;
    }
    // CountAndMakeRun
    std::size_t run = 2;
    const bool descending = compare(work[1], work[0]) < 0;
    for (std::size_t i = 2; i < n; ++i) {
        const double order = compare(work[i], work[i - 1]);
        if (descending ? order >= 0 : order < 0) break;
        ++run;
    }
    if (descending) std::reverse(work.begin(), work.begin() + static_cast<std::ptrdiff_t>(run));
    // BinaryInsertionSort
    for (std::size_t start = run; start < n; ++start) {
        std::size_t left = 0;
        std::size_t right = start;
        Value pivot = work[start];
        while (left < right) {
            const std::size_t mid = left + ((right - left) >> 1);
            if (compare(pivot, work[mid]) < 0) right = mid;
            else left = mid + 1;
        }
        for (std::size_t p = start; p > left; --p) work[p] = work[p - 1];
        work[left] = std::move(pivot);
    }
}

bool isNumericForSort(const Value& v) {
    if (v.isNumber()) return true;
    return v.isString() && !v.asString().empty() && !std::isnan(js::stringToNumber(v.asString()));
}

std::string stringOrEmpty(const Value& v) { return v.isNullish() ? std::string() : js::toString(v); }

Value sortBuiltin(const Object& args) {
    const Value array = arg(args, "array");
    if (!array.isArray()) return array;
    const std::string field = stringOrEmpty(arg(args, "field"));
    const Value direction = arg(args, "direction");
    const bool desc = (direction.isNullish() ? std::string("asc") : js::toString(direction)) == "desc";
    std::vector<Value> work = array.asArray();
    v8Sort(work, [&](const Value& a, const Value& b) {
        const Value av = field.empty() ? a : resolveField(a, field);
        const Value bv = field.empty() ? b : resolveField(b, field);
        if (isNumericForSort(av) && isNumericForSort(bv)) {
            const double diff = js::toNumber(av) - js::toNumber(bv);
            return desc ? -diff : diff;
        }
        const double cmp = js::localeCompare(stringOrEmpty(av), stringOrEmpty(bv));
        return desc ? -cmp : cmp;
    });
    return Value(std::move(work));
}

Value filterBuiltin(const Object& args) {
    const Value array = arg(args, "array");
    if (!array.isArray()) return Value(Array());
    const std::string field = stringOrEmpty(arg(args, "field"));
    const Value op = arg(args, "operator");
    const std::string o = op.isNullish() ? std::string("==") : js::toString(op);
    const Value value = arg(args, "value");
    Array out;
    for (const Value& item : array.asArray()) {
        const Value v = field.empty() ? item : resolveField(item, field);
        bool keep = false;
        if (o == "==") keep = js::looselyEqual(v, value);
        else if (o == "!=") keep = !js::looselyEqual(v, value);
        else if (o == ">") keep = js::toNumber(v) > js::toNumber(value);
        else if (o == "<") keep = js::toNumber(v) < js::toNumber(value);
        else if (o == ">=") keep = js::toNumber(v) >= js::toNumber(value);
        else if (o == "<=") keep = js::toNumber(v) <= js::toNumber(value);
        else if (o == "contains") keep = stringOrEmpty(v).find(stringOrEmpty(value)) != std::string::npos;
        if (keep) out.push_back(item);
    }
    return Value(std::move(out));
}

}  // namespace

Value callBuiltinFunction(std::string_view name, const Object& args) {
    if (name == "Count") {
        const Value a = arg(args, "array");
        return Value(a.isArray() ? static_cast<double>(a.asArray().size()) : 0.0);
    }
    if (name == "First" || name == "Last") {
        const Value a = arg(args, "array");
        if (!a.isArray() || a.asArray().empty()) return Value();
        const Value& item = name == "First" ? a.asArray().front() : a.asArray().back();
        return item.isNullish() ? Value() : item;
    }
    if (name == "Sum") {
        const Value a = arg(args, "numbers");
        return Value(a.isArray() ? sumOf(a.asArray()) : 0.0);
    }
    if (name == "Avg") {
        const Value a = arg(args, "numbers");
        if (!a.isArray() || a.asArray().empty()) return Value(0.0);
        return Value(sumOf(a.asArray()) / static_cast<double>(a.asArray().size()));
    }
    if (name == "Min" || name == "Max") {
        const Value a = arg(args, "numbers");
        if (!a.isArray() || a.asArray().empty()) return Value(0.0);
        const Array& xs = a.asArray();
        double acc = js::toNumber(xs.front());
        for (const Value& x : xs) acc = name == "Min" ? jsMin(acc, js::toNumber(x)) : jsMax(acc, js::toNumber(x));
        return Value(acc);
    }
    if (name == "Sort") return sortBuiltin(args);
    if (name == "Filter") return filterBuiltin(args);
    if (name == "Round") {
        const Value decimals = arg(args, "decimals");
        const double factor = std::pow(10.0, decimals.isNullish() ? 0.0 : js::toNumber(decimals));
        return elementwise(arg(args, "number"), [factor](double x) { return js::round(x * factor) / factor; });
    }
    if (name == "Abs") return elementwise(arg(args, "number"), [](double x) { return std::fabs(x); });
    if (name == "Floor") return elementwise(arg(args, "number"), [](double x) { return std::floor(x); });
    if (name == "Ceil") return elementwise(arg(args, "number"), [](double x) { return std::ceil(x); });
    return Value();
}

}  // namespace ashlar::detail
