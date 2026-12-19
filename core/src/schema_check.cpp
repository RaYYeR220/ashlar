#include "schema_check.h"

#include <ashlar/js.h>
#include <ashlar/json.h>

namespace ashlar::detail {
namespace {

bool isComposite(const Value& s) {
    return s.find("$ref") || s.find("anyOf") || s.find("oneOf") || s.find("allOf");
}

// `{ $ref: "#/$defs/Name" }` -> "Name".
std::optional<std::string> refName(const Value& s) {
    const Value* ref = s.find("$ref");
    if (!ref || !ref->isString()) return std::nullopt;
    const std::string& r = ref->asString();
    const std::size_t slash = r.rfind('/');
    return slash == std::string::npos ? r : r.substr(slash + 1);
}

struct ScalarInfo {
    const char* expectedType = nullptr;  // "string", "number" or "boolean"
    const Array* enumValues = nullptr;   // `enum`, or a `const` read as a one-value enum
    Array constValue;
};

// The schema's scalar type or allowed values. Read `allowed()` for the enum: a `const` lives
// in the info itself.
ScalarInfo scalarInfo(const Value& s) {
    ScalarInfo info;
    if (const Value* e = s.find("enum"); e && e->isArray()) {
        info.enumValues = &e->asArray();
        return info;
    }
    if (const Value* c = s.find("const")) {
        info.constValue.push_back(*c);
        return info;
    }
    const Value* type = s.find("type");
    if (type && type->isString()) {
        const std::string& t = type->asString();
        if (t == "string") info.expectedType = "string";
        else if (t == "number" || t == "integer") info.expectedType = "number";
        else if (t == "boolean") info.expectedType = "boolean";
    }
    return info;
}

const Array* allowed(const ScalarInfo& info) { return info.enumValues ? info.enumValues : info.constValue.empty() ? nullptr : &info.constValue; }

const char* jsType(const Value& v) { return v.isArray() ? "array" : js::typeOf(v); }

bool isScalar(const Value& v) { return v.isString() || v.isNumber() || v.isBool(); }

std::string joinJson(const Array& values, std::string_view sep) {
    std::string out;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i) out.append(sep);
        out += json::write(values[i]);
    }
    return out;
}

// The type a hint prints for a param: a $ref name, an enum, or a scalar type.
std::optional<std::string> typeFromSchema(const Value& p) {
    if (!p.isObject()) return std::nullopt;
    if (auto ref = refName(p)) return ref;
    ScalarInfo leaf = scalarInfo(p);
    if (const Array* values = allowed(leaf)) return joinJson(*values, "|");
    if (leaf.expectedType) return std::string(leaf.expectedType);
    if (const Value* t = p.find("type"); t && t->isString()) return t->asString();
    return std::nullopt;
}

std::vector<std::optional<std::string>> slotRefNames(const Value& s) {
    std::vector<std::optional<std::string>> names;
    const Value* options = s.find("anyOf");
    if (!options) options = s.find("oneOf");
    if (options && options->isArray()) {
        for (const Value& o : options->asArray()) names.push_back(refName(o));
    } else {
        names.push_back(refName(s));
    }
    return names;
}

bool isOnlyComponentSlot(const Value& s, const CheckContext& ctx) {
    const auto names = slotRefNames(s);
    if (names.empty() || !ctx.library) return false;
    for (const auto& n : names) {
        if (!n || !ctx.library->component(*n)) return false;
    }
    return true;
}

std::optional<Value> schemaDefault(const Value& s) {
    if (const Value* d = s.find("default")) return *d;
    return std::nullopt;
}

bool validateElementPosition(const Element& el, const Value& s, std::string_view component, const JsonPath& path,
                             CheckContext& ctx) {
    if (isComposite(s)) return false;
    const Value* type = s.find("type");
    if ((type && type->isString()) || (s.find("enum") && s.find("enum")->isArray()) || s.find("const")) {
        pushIssue(ctx, component, path.str(),
                  issue::typeMismatch(component, path.str(), type && type->isString() ? type->asString() : "a literal value",
                                      "component \"" + el.typeName + "\""));
        return true;
    }
    return false;
}

Checked validateObjectValue(const Value& value, const Value& s, std::string_view component, const JsonPath& path,
                            CheckContext& ctx) {
    if (!value.isObject()) {
        if (value.isAction() || value.isBinding()) return Checked::same();
        pushIssue(ctx, component, path.str(), issue::typeMismatch(component, path.str(), "object", jsType(value)));
        return Checked::invalid();
    }
    const Object& obj = value.asObject();
    std::optional<Object> out;
    const Value* propsValue = s.find("properties");
    const Object emptyProps;
    const Object& props = propsValue && propsValue->isObject() ? propsValue->asObject() : emptyProps;
    std::vector<std::string> required;
    if (const Value* r = s.find("required"); r && r->isArray()) {
        for (const Value& k : r->asArray()) {
            if (k.isString()) required.push_back(k.asString());
        }
    }
    const auto isRequired = [&](const std::string& key) {
        for (const auto& r : required) {
            if (r == key) return true;
        }
        return false;
    };
    bool invalid = false;
    // Structural checks wait for complete input.
    if (!ctx.partial) {
        for (const std::string& key : required) {
            const Value* present = obj.find(key);
            if (!present || present->isNullish()) {
                const Value* sub = props.find(key);
                if (std::optional<Value> fallback = sub ? schemaDefault(*sub) : std::nullopt) {
                    if (!out) out = obj;
                    out->set(key, *fallback);
                    continue;
                }
                const std::string keyPath = path.child(key).str();
                pushIssue(ctx, component, keyPath,
                          present ? issue::nullRequired(keyPath, {}) : issue::missingRequired(keyPath, {}));
                invalid = true;
            }
        }
    }
    for (const auto& [key, sub] : props) {
        const Value* current = obj.find(key);
        if (!current) continue;
        Checked next = validateSchemaValue(*current, sub, component, path.child(key), ctx);
        if (next.state == Checked::State::Invalid) {
            next = resolveInvalidValue(isRequired(key), schemaDefault(sub));
            if (next.state == Checked::State::Invalid) {
                invalid = true;
                continue;
            }
        }
        if (next.state == Checked::State::Same) continue;
        if (!out) out = obj;
        if (next.state == Checked::State::Omit) out->erase(key);
        else out->set(key, std::move(next.value));
    }
    if (invalid) return Checked::invalid();
    return out ? Checked::replaced(Value(std::move(*out))) : Checked::same();
}

Checked validateArrayValue(const Value& value, const Value& s, std::string_view component, const JsonPath& path,
                           CheckContext& ctx) {
    if (!value.isArray()) {
        pushIssue(ctx, component, path.str(), issue::typeMismatch(component, path.str(), "array", jsType(value)));
        return Checked::invalid();
    }
    const Value* items = s.find("items");
    if (!items || !items->isObject()) return Checked::same();
    const Array& arr = value.asArray();
    std::optional<Array> out;
    for (std::size_t i = 0; i < arr.size(); ++i) {
        Checked next = validateSchemaValue(arr[i], *items, component, path.child(i), ctx);
        if (next.state != Checked::State::Same && !out) out = Array(arr.begin(), arr.begin() + static_cast<std::ptrdiff_t>(i));
        if (!out) continue;
        if (next.state == Checked::State::Same) out->push_back(arr[i]);
        else if (next.state == Checked::State::Replaced) out->push_back(std::move(next.value));
    }
    return out ? Checked::replaced(Value(std::move(*out))) : Checked::same();
}

// Enum membership waits for the stream end; scalar type checks do not (a wrong type stays wrong).
bool validateLeafValue(const Value& value, const Value& s, std::string_view component, const JsonPath& path,
                       CheckContext& ctx) {
    const ScalarInfo leaf = scalarInfo(s);
    const Array* values = allowed(leaf);
    if (!leaf.expectedType && !values) return false;
    if (values && ctx.partial) return false;
    if (values) {
        if (!isScalar(value)) return false;
        for (const Value& option : *values) {
            if (js::sameValueZero(option, value)) return false;
        }
        pushIssue(ctx, component, path.str(),
                  issue::typeMismatch(component, path.str(), "one of [" + joinJson(*values, ", ") + "]", json::write(value)));
        return true;
    }
    if (std::string_view(leaf.expectedType) != js::typeOf(value)) {
        pushIssue(ctx, component, path.str(), issue::typeMismatch(component, path.str(), leaf.expectedType, jsType(value)));
        return true;
    }
    return false;
}

}  // namespace

namespace issue {

Issue typeMismatch(std::string_view, std::string_view path, std::string_view expected, std::string_view actual) {
    return {"type-mismatch",
            "field \"" + std::string(path) + "\" expects " + std::string(expected) + " but got " + std::string(actual)};
}

Issue missingRequired(std::string_view path, std::string_view signature) {
    std::string m = "missing required field \"" + std::string(path) + "\"";
    if (!signature.empty()) m += " \xE2\x80\x94 signature: " + std::string(signature);
    return {"missing-required", std::move(m)};
}

Issue nullRequired(std::string_view path, std::string_view signature) {
    std::string m = "required field \"" + std::string(path) + "\" cannot be null";
    if (!signature.empty()) m += " \xE2\x80\x94 signature: " + std::string(signature);
    return {"null-required", std::move(m)};
}

Issue unknownComponent(std::string_view component, const Library* library) {
    std::string m = "Unknown component \"" + std::string(component) + "\" \xE2\x80\x94 not found in catalog or builtins";
    if (library && !library->components().empty()) {
        m += ". Available components: ";
        bool first = true;
        for (const ComponentDef& c : library->components()) {
            if (!first) m += ", ";
            first = false;
            m += c.name;
        }
    }
    return {"unknown-component", std::move(m)};
}

Issue inlineReserved(std::string_view component) {
    return {"inline-reserved", std::string(component) + "() must be declared as a top-level statement, not used inline as a value"};
}

Issue excessArgs(std::string_view component, std::size_t declared, std::size_t got) {
    return {"excess-args", std::string(component) + " takes " + std::to_string(declared) + " arg(s), got " +
                               std::to_string(got) + " (" + std::to_string(got - declared) + " excess dropped)"};
}

Issue unknownFunction(std::string_view component) {
    return {"unknown-function",
            "Unknown function \"@" + std::string(component) + "\": not a built-in or action step. The call evaluates to null"};
}

Issue queryCycle(const std::vector<std::string>& cycle) {
    std::string names;
    for (std::size_t i = 0; i < cycle.size(); ++i) {
        if (i) names += ", ";
        names += cycle[i];
    }
    return {"query-cycle", "Queries " + names + " read each other's results, so none of them can run first. They do not run"};
}

Issue noRoot(std::string_view rootComponent, NoRoot reason) {
    switch (reason) {
        case NoRoot::NotComponent: return {"no-root", "root does not evaluate to a component"};
        case NoRoot::Fallback:
            return {"no-root",
                    "No root statement. Rendering the first statement that calls the root component " + std::string(rootComponent),
                    true};
        case NoRoot::Missing:
            break;
    }
    if (rootComponent.empty()) return {"no-root", "No root statement"};
    return {"no-root", "No root statement, and no statement calls the root component " + std::string(rootComponent)};
}

}  // namespace issue

void pushIssue(CheckContext& ctx, std::string_view component, std::string_view path, Issue found) {
    if (!ctx.errors) return;
    Error e;
    e.source = "parser";
    e.code = std::move(found.code);
    e.message = std::move(found.message);
    e.component = std::string(component);
    if (!path.empty()) e.path = std::string(path);
    e.statementId = ctx.statementId;
    e.warning = found.warning;
    ctx.errors->push_back(std::move(e));
}

Checked resolveInvalidValue(bool required, const std::optional<Value>& defaultValue) {
    if (defaultValue) return Checked::replaced(*defaultValue);
    return required ? Checked::invalid() : Checked::omit();
}

Checked validateSchemaValue(const Value& value, const Value& schema, std::string_view component, const JsonPath& path,
                            CheckContext& ctx) {
    if (!schema.isObject()) return Checked::same();
    if (value.isNullish() || value.isExpr()) return Checked::same();
    if (value.isElement()) {
        return validateElementPosition(value.asElement(), schema, component, path, ctx) ? Checked::invalid() : Checked::same();
    }
    if (isComposite(schema)) {
        // Data in a slot that takes only components is invalid.
        if (!isOnlyComponentSlot(schema, ctx)) return Checked::same();
        std::string expected;
        for (const auto& n : slotRefNames(schema)) {
            if (!expected.empty()) expected += " | ";
            expected += n.value_or("undefined");
        }
        const char* actual = value.isArray() ? "array" : value.isObject() || value.isAction() || value.isBinding() ? "plain object" : js::typeOf(value);
        pushIssue(ctx, component, path.str(), issue::typeMismatch(component, path.str(), expected, actual));
        return Checked::invalid();
    }
    const Value* type = schema.find("type");
    if (type && type->isString() && type->asString() == "object") return validateObjectValue(value, schema, component, path, ctx);
    if (type && type->isString() && type->asString() == "array") return validateArrayValue(value, schema, component, path, ctx);
    return validateLeafValue(value, schema, component, path, ctx) ? Checked::invalid() : Checked::same();
}

std::string paramsSignature(std::string_view component, const std::vector<ParamDef>& params) {
    std::string out(component);
    out.push_back('(');
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (i) out += ", ";
        out += params[i].name;
        if (params[i].required) out.push_back('*');
        if (auto t = typeFromSchema(params[i].schema)) out += ": " + *t;
    }
    out.push_back(')');
    return out;
}

}  // namespace ashlar::detail
