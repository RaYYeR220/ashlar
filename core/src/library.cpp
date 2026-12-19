#include <ashlar/library.h>

#include <ashlar/json.h>

#include "builtin_table.h"

#include <set>

namespace ashlar {

bool isBuiltinCall(std::string_view name) noexcept { return detail::findBuiltin(name) != nullptr; }

bool isReservedCall(std::string_view name) noexcept { return name == "Query" || name == "Mutation"; }

const ParamDef* ComponentDef::param(std::string_view propName) const {
    for (const ParamDef& p : params) {
        if (p.name == propName) return &p;
    }
    return nullptr;
}

bool ComponentDef::isBindable(std::string_view propName) const {
    for (const std::string& b : bindable) {
        if (b == propName) return true;
    }
    return false;
}

namespace {

using DataDefs = std::unordered_map<std::string, Value>;

// `{ $ref: "#/$defs/ActionExpression" }` -> the referenced body plus the keys beside the $ref,
// so data shapes validate as inline schemas. A type that refers to itself stays a $ref inside
// its own body, which ends the inlining.
Value inlineDataRefs(const Value& node, const DataDefs& defs, std::set<std::string>& inlining) {
    if (node.isArray()) {
        Array out;
        out.reserve(node.asArray().size());
        for (const Value& item : node.asArray()) out.push_back(inlineDataRefs(item, defs, inlining));
        return Value(std::move(out));
    }
    if (!node.isObject()) return node;
    const Value* ref = node.find("$ref");
    if (ref && ref->isString()) {
        const auto it = defs.find(ref->asString());
        if (it == defs.end() || inlining.count(ref->asString())) return node;
        inlining.insert(ref->asString());
        const Value body = inlineDataRefs(it->second, defs, inlining);
        inlining.erase(ref->asString());
        Object out = body.isObject() ? body.asObject() : Object();
        for (const auto& [key, value] : node.asObject()) {
            if (key != "$ref") out.set(key, value);
        }
        return Value(std::move(out));
    }
    Object out;
    for (const auto& [key, value] : node.asObject()) out.set(key, inlineDataRefs(value, defs, inlining));
    return Value(std::move(out));
}

std::vector<ParamDef> compileParams(const Value& def, const DataDefs& defs) {
    std::vector<ParamDef> params;
    const Value* properties = def.find("properties");
    if (!properties || !properties->isObject()) return params;
    std::set<std::string> requiredNames;
    if (const Value* req = def.find("required"); req && req->isArray()) {
        for (const Value& r : req->asArray()) {
            if (r.isString()) requiredNames.insert(r.asString());
        }
    }
    for (const auto& [key, schema] : properties->asObject()) {
        ParamDef p;
        p.name = key;
        p.required = requiredNames.count(key) > 0;
        std::set<std::string> inlining;
        p.schema = defs.empty() ? schema : inlineDataRefs(schema, defs, inlining);
        if (const Value* d = p.schema.find("default")) p.defaultValue = *d;
        params.push_back(std::move(p));
    }
    return params;
}

// Props printed `name?: $binding<...>` in a signature.
std::vector<std::string> bindableProps(std::string_view signature) {
    std::vector<std::string> out;
    constexpr std::string_view marker = ": $binding<";
    std::size_t at = signature.find(marker);
    while (at != std::string_view::npos) {
        std::size_t end = at;
        if (end > 0 && signature[end - 1] == '?') --end;
        std::size_t start = end;
        while (start > 0) {
            const char c = signature[start - 1];
            const bool word = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
            if (!word) break;
            --start;
        }
        if (start < end) out.emplace_back(signature.substr(start, end - start));
        at = signature.find(marker, at + marker.size());
    }
    return out;
}

bool isZodHoistedName(std::string_view name) {
    constexpr std::string_view prefix = "__schema";
    if (name.substr(0, prefix.size()) != prefix || name.size() == prefix.size()) return false;
    for (char c : name.substr(prefix.size())) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}

CallDef builtinDef(const detail::BuiltinInfo& b) {
    CallDef def;
    def.kind = b.kind == detail::BuiltinKind::Function ? CallKind::Function : CallKind::Action;
    def.builtin = true;
    def.lazy = b.lazy;
    for (std::size_t i = 0; i < b.paramCount; ++i) {
        ParamDef p;
        p.name = std::string(b.params[i]);
        p.required = b.name == "Action";
        def.params.push_back(std::move(p));
    }
    return def;
}

}  // namespace

Library::LoadResult Library::fromSpecJson(std::string_view text) {
    json::ParseError err;
    std::optional<Value> spec = json::parse(text, &err);
    if (!spec) return {nullptr, "library spec is not valid JSON: " + err.message};
    return fromSpec(*spec);
}

Library::LoadResult Library::fromSpec(const Value& spec) {
    if (!spec.isObject()) return {nullptr, "library spec must be an object"};
    const Value* schema = spec.find("schema");
    if (!schema || !schema->isObject()) return {nullptr, "library spec has no schema object"};

    auto lib = std::make_shared<Library>();
    if (const Value* root = spec.find("root"); root && root->isString()) lib->root_ = root->asString();

    const Value* defsValue = schema->find("$defs");
    lib->defs_ = defsValue && defsValue->isObject() ? *defsValue : Value(Object());
    const Object& defs = lib->defs_.asObject();
    if (const Value* f = schema->find("functions"); f && f->isObject()) lib->functions_ = *f;
    if (const Value* a = schema->find("actions"); a && a->isObject()) {
        lib->actions_ = *a;
        for (const auto& entry : a->asObject()) lib->actionNames_.push_back(entry.first);
    }

    // Components are the schema's `properties` keys; without them, every $defs entry that is
    // not an action shape.
    std::set<std::string> componentNames;
    const Value* properties = schema->find("properties");
    const bool hasProperties = properties && properties->isObject();
    if (hasProperties) {
        for (const auto& entry : properties->asObject()) componentNames.insert(entry.first);
    }
    std::set<std::string> actionShapes = {"ActionExpression", "OpenUrl", "ToAssistant"};
    for (const std::string& n : lib->actionNames_) actionShapes.insert(n);

    DataDefs dataDefs;
    for (const auto& [name, body] : defs) {
        if (isZodHoistedName(name)) continue;
        const bool isData = hasProperties ? componentNames.count(name) == 0 : actionShapes.count(name) > 0;
        if (isData) dataDefs.emplace("#/$defs/" + name, body);
    }

    const Value* componentSpecs = spec.find("components");
    for (const auto& [name, body] : defs) {
        const bool isComponent = hasProperties ? componentNames.count(name) > 0
                                               : dataDefs.count("#/$defs/" + name) == 0;
        if (!isComponent) continue;
        ComponentDef def;
        def.name = name;
        def.params = compileParams(body, dataDefs);
        if (componentSpecs) {
            if (const Value* c = componentSpecs->find(name)) {
                if (const Value* sig = c->find("signature"); sig && sig->isString()) {
                    def.signature = sig->asString();
                    def.bindable = bindableProps(def.signature);
                }
                if (const Value* d = c->find("description"); d && d->isString()) def.description = d->asString();
            }
        }
        if (def.description.empty()) {
            if (const Value* d = body.find("description"); d && d->isString()) def.description = d->asString();
        }
        lib->componentIndex_.emplace(name, lib->components_.size());
        lib->components_.push_back(std::move(def));
    }

    for (const detail::BuiltinInfo& b : detail::kBuiltins) lib->callDefs_[std::string(b.name)] = builtinDef(b);
    if (lib->functions_.isObject()) {
        for (const auto& [name, fn] : lib->functions_.asObject()) {
            CallDef def;
            def.kind = CallKind::Function;
            if (const Value* params = fn.find("params")) def.params = compileParams(*params, dataDefs);
            lib->callDefs_[name] = std::move(def);
        }
    }
    if (lib->actions_.isObject()) {
        for (const auto& [name, action] : lib->actions_.asObject()) {
            CallDef def;
            def.kind = CallKind::Action;
            if (const Value* params = action.find("params")) def.params = compileParams(*params, dataDefs);
            lib->callDefs_[name] = std::move(def);
        }
    }
    return {std::move(lib), {}};
}

const ComponentDef* Library::component(std::string_view name) const {
    const auto it = componentIndex_.find(std::string(name));
    return it == componentIndex_.end() ? nullptr : &components_[it->second];
}

const CallDef* Library::callDef(std::string_view name) const {
    const auto it = callDefs_.find(std::string(name));
    return it == callDefs_.end() ? nullptr : &it->second;
}

const Value* Library::functionSchema(std::string_view name) const { return functions_.find(name); }

const Value* Library::actionSchema(std::string_view name) const { return actions_.find(name); }

void Library::setFunction(std::string name, LibraryFunction fn) { implementations_[std::move(name)] = std::move(fn); }

const LibraryFunction* Library::function(std::string_view name) const {
    const auto it = implementations_.find(std::string(name));
    return it == implementations_.end() ? nullptr : &it->second;
}

const Value* Library::componentSchema(std::string_view name) const { return defs_.find(name); }

}  // namespace ashlar
