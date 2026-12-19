// Libraries authored in code, ported from lang-core 1.3.1 (library.ts, extend.ts, signature.ts)
// with the part of zod 4's toJSONSchema those files rely on (to-json-schema.js and the
// processors for the schema kinds Schema offers). The JSON Schema is produced the way zod
// produces it: schemas are visited depth first and recorded in a "seen" table keyed by identity,
// named ones are moved to $defs, wrappers are flattened into what they wrap, and bare type unions
// are compacted. Doing it the same way, rather than writing the result directly, is what keeps
// key order and $defs order identical.

#include <ashlar/authoring.h>

#include <ashlar/js.h>
#include <ashlar/json.h>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace ashlar {

namespace detail {

enum class SchemaKind : std::uint8_t {
    String,
    Number,
    Boolean,
    Any,
    Enum,
    Literal,
    Array,
    Object,
    Union,
    Record,
    Optional,
    Nullable,
    Default,
    Component,
    ActionExpression,
    ActionRef,
};

using NodePtr = std::shared_ptr<const SchemaNode>;

struct SchemaNode {
    SchemaKind kind = SchemaKind::Any;
    /// Enum values.
    std::vector<std::string> values;
    /// Literal value; Default value.
    Value value;
    /// Array: [element]. Union: options. Record: [key, value]. Optional, Nullable, Default:
    /// [inner]. Object: the shape's values, parallel to `keys`.
    std::vector<NodePtr> children;
    std::vector<std::string> keys;
    /// Component or action name (Component, ActionRef).
    std::string ref;
    /// tagSchemaId: the name signatures print...
    std::string promptName;
    /// ...and the $defs name (dropped when extend() rebuilds the type).
    std::string jsonName;
    bool reactive = false;
};

}  // namespace detail

using detail::NodePtr;
using detail::SchemaKind;
using detail::SchemaNode;

namespace {

NodePtr makeNode(SchemaKind kind) {
    auto n = std::make_shared<SchemaNode>();
    n->kind = kind;
    return n;
}

NodePtr wrap(SchemaKind kind, const NodePtr& inner) {
    auto n = std::make_shared<SchemaNode>();
    n->kind = kind;
    n->children.push_back(inner);
    return n;
}

// JavaScript property order: array-index keys ascending, then the rest in insertion order.
template <typename T>
void jsOrder(std::vector<std::pair<std::string, T>>& entries) {
    std::stable_partition(entries.begin(), entries.end(), [](const auto& e) { return isArrayIndexKey(e.first); });
    auto indexEnd = std::find_if(entries.begin(), entries.end(), [](const auto& e) { return !isArrayIndexKey(e.first); });
    std::stable_sort(entries.begin(), indexEnd, [](const auto& a, const auto& b) {
        return a.first.size() != b.first.size() ? a.first.size() < b.first.size() : a.first < b.first;
    });
}

}  // namespace

// ─── Schema ────────────────────────────────────────────────────────────────

Schema::Schema() : node_(makeNode(SchemaKind::Any)) {}
Schema Schema::string() { return Schema(makeNode(SchemaKind::String)); }
Schema Schema::number() { return Schema(makeNode(SchemaKind::Number)); }
Schema Schema::boolean() { return Schema(makeNode(SchemaKind::Boolean)); }
Schema Schema::any() { return Schema(makeNode(SchemaKind::Any)); }

Schema Schema::enumOf(std::vector<std::string> values) {
    auto n = std::make_shared<SchemaNode>();
    n->kind = SchemaKind::Enum;
    n->values = std::move(values);
    return Schema(std::move(n));
}

Schema Schema::literal(Value value) {
    auto n = std::make_shared<SchemaNode>();
    n->kind = SchemaKind::Literal;
    n->value = std::move(value);
    return Schema(std::move(n));
}

Schema Schema::array(Schema element) { return Schema(wrap(SchemaKind::Array, element.node())); }

Schema Schema::object(std::vector<std::pair<std::string, Schema>> shape) {
    // A repeated key keeps its first position and its last schema, as in a JavaScript object.
    std::vector<std::pair<std::string, Schema>> unique;
    for (auto& entry : shape) {
        auto it = std::find_if(unique.begin(), unique.end(), [&entry](const auto& e) { return e.first == entry.first; });
        if (it != unique.end()) {
            it->second = std::move(entry.second);
        } else {
            unique.push_back(std::move(entry));
        }
    }
    jsOrder(unique);
    auto n = std::make_shared<SchemaNode>();
    n->kind = SchemaKind::Object;
    for (auto& [key, schema] : unique) {
        n->keys.push_back(key);
        n->children.push_back(schema.node());
    }
    return Schema(std::move(n));
}

Schema Schema::unionOf(std::vector<Schema> options) {
    auto n = std::make_shared<SchemaNode>();
    n->kind = SchemaKind::Union;
    for (const Schema& o : options) n->children.push_back(o.node());
    return Schema(std::move(n));
}

Schema Schema::record(Schema key, Schema value) {
    auto n = std::make_shared<SchemaNode>();
    n->kind = SchemaKind::Record;
    n->children = {key.node(), value.node()};
    return Schema(std::move(n));
}

Schema Schema::component(std::string name) {
    auto n = std::make_shared<SchemaNode>();
    n->kind = SchemaKind::Component;
    n->ref = std::move(name);
    return Schema(std::move(n));
}

Schema Schema::action() {
    auto n = std::make_shared<SchemaNode>();
    n->kind = SchemaKind::ActionExpression;
    n->promptName = "ActionExpression";
    return Schema(std::move(n));
}

Schema Schema::actionRef(std::string name) {
    auto n = std::make_shared<SchemaNode>();
    n->kind = SchemaKind::ActionRef;
    n->ref = std::move(name);
    return Schema(std::move(n));
}

Schema Schema::optional() const { return Schema(wrap(SchemaKind::Optional, node_)); }
Schema Schema::nullable() const { return Schema(wrap(SchemaKind::Nullable, node_)); }

Schema Schema::withDefault(Value value) const {
    auto n = std::make_shared<SchemaNode>();
    n->kind = SchemaKind::Default;
    n->children.push_back(node_);
    n->value = json::roundTrip(value);
    return Schema(std::move(n));
}

Schema Schema::bindable() const {
    auto n = std::make_shared<SchemaNode>(*node_);
    n->reactive = true;
    return Schema(std::move(n));
}

Schema Schema::named(std::string name) const {
    auto n = std::make_shared<SchemaNode>(*node_);
    n->promptName = name;
    n->jsonName = std::move(name);
    return Schema(std::move(n));
}

// ─── Library model ─────────────────────────────────────────────────────────

namespace {

// A defined component. Its identity (the object) is what zod's registry keys on.
struct Component {
    std::string name;
    std::string description;
    NodePtr props;
};
using ComponentPtr = std::shared_ptr<const Component>;

// The components a schema's component refs resolve against.
struct ComponentTable {
    std::vector<ComponentPtr> list;
    ComponentPtr find(std::string_view name) const {
        for (const ComponentPtr& c : list) {
            if (c->name == name) return c;
        }
        return nullptr;
    }
};
using TablePtr = std::shared_ptr<const ComponentTable>;

// A defined function or action. Its component refs resolve against the components of the
// library it was defined in: after extend() replaces a component, a function written against
// the old one still refers to the old one, as a zod schema object would.
struct Call {
    std::string name;
    std::string description;
    NodePtr params;
    NodePtr returns;
    TablePtr table;
};
using CallPtr = std::shared_ptr<const Call>;

NodePtr shapeNode(const Shape& shape) { return Schema::object(shape).node(); }

const SchemaNode* unwrap(const SchemaNode* n) {
    while (n->kind == SchemaKind::Optional || n->kind == SchemaKind::Default || n->kind == SchemaKind::Nullable) n = n->children[0].get();
    return n;
}

bool isOptionalType(const SchemaNode* n) {
    return n->kind == SchemaKind::Optional || n->kind == SchemaKind::Default || n->kind == SchemaKind::Nullable;
}

// zod's `optout`: "optional" for .optional(), the inner one's for .nullable(), set by any
// option of a union.
bool optoutOptional(const SchemaNode* n) {
    switch (n->kind) {
        case SchemaKind::Optional: return true;
        case SchemaKind::Nullable: return optoutOptional(n->children[0].get());
        case SchemaKind::Union:
            for (const NodePtr& o : n->children) {
                if (optoutOptional(o.get())) return true;
            }
            return false;
        default: return false;
    }
}

}  // namespace

struct AuthoredLibrary::Impl {
    TablePtr table;
    std::optional<std::vector<ComponentGroup>> groups;
    std::vector<CallPtr> functions;
    std::vector<CallPtr> actions;
    std::optional<std::string> root;
    std::optional<std::string> id;

    bool isAction(std::string_view name) const {
        for (const CallPtr& a : actions) {
            if (a->name == name) return true;
        }
        return false;
    }
};

namespace {

// ─── Signatures (signature.ts) ─────────────────────────────────────────────

std::optional<std::string> resolveTypeAnnotation(const SchemaNode* schema);

std::string literalText(const Value& v) {
    if (v.isString()) return "\"" + v.asString() + "\"";
    return js::toString(v);
}

std::optional<std::string> resolveBaseType(const SchemaNode* inner) {
    if (inner->kind == SchemaKind::ActionRef) return "@" + inner->ref;
    if (inner->kind == SchemaKind::Component) return inner->ref;
    if (!inner->promptName.empty()) return inner->promptName;
    if (inner->kind == SchemaKind::Union) {
        std::vector<std::string> names;
        for (const NodePtr& o : inner->children) {
            if (auto t = resolveTypeAnnotation(o.get())) names.push_back(*t);
        }
        if (!names.empty()) {
            std::string out;
            for (std::size_t i = 0; i < names.size(); ++i) out += (i ? " | " : "") + names[i];
            return out;
        }
    }
    if (inner->kind == SchemaKind::Array) {
        const SchemaNode* element = inner->children[0].get();
        auto innerType = resolveTypeAnnotation(element);
        if (!innerType) return std::nullopt;
        return unwrap(element)->kind == SchemaKind::Union ? "(" + *innerType + ")[]" : *innerType + "[]";
    }
    switch (inner->kind) {
        case SchemaKind::String: return std::string("string");
        case SchemaKind::Number: return std::string("number");
        case SchemaKind::Boolean: return std::string("boolean");
        case SchemaKind::Any: return std::string("any");
        case SchemaKind::Record: {
            auto key = resolveTypeAnnotation(inner->children[0].get());
            auto value = resolveTypeAnnotation(inner->children[1].get());
            return "Record<" + key.value_or("string") + ", " + value.value_or("any") + ">";
        }
        case SchemaKind::Enum: {
            std::string out;
            for (std::size_t i = 0; i < inner->values.size(); ++i) out += (i ? " | \"" : "\"") + inner->values[i] + "\"";
            return out;
        }
        case SchemaKind::Literal: return literalText(inner->value);
        case SchemaKind::Object: {
            std::string out = "{";
            for (std::size_t i = 0; i < inner->keys.size(); ++i) {
                const SchemaNode* field = inner->children[i].get();
                if (i) out += ", ";
                out += inner->keys[i];
                if (isOptionalType(field)) out += "?";
                if (auto t = resolveTypeAnnotation(field)) out += ": " + *t;
            }
            return out + "}";
        }
        default: return std::string("any");
    }
}

std::optional<std::string> resolveTypeAnnotation(const SchemaNode* schema) {
    auto base = resolveBaseType(unwrap(schema));
    if (!base) return std::nullopt;
    return schema->reactive ? "$binding<" + *base + ">" : *base;
}

// schemaSignature(): `Name(a: T, b?: U)` plus ` → R` with a return type.
std::string schemaSignature(const std::string& name, const SchemaNode* params, const SchemaNode* returns) {
    std::string out = name + "(";
    for (std::size_t i = 0; i < params->keys.size(); ++i) {
        const SchemaNode* field = params->children[i].get();
        const bool optional = isOptionalType(field);
        if (i) out += ", ";
        if (auto t = resolveTypeAnnotation(field)) {
            out += params->keys[i] + (optional ? "?: " : ": ") + *t;
        } else if (unwrap(field)->kind == SchemaKind::Array) {
            out += "[" + params->keys[i] + "]" + (optional ? "?" : "");
        } else {
            out += params->keys[i] + (optional ? "?" : "");
        }
    }
    out += ")";
    if (returns) {
        if (auto t = resolveTypeAnnotation(returns)) out += " → " + *t;
    }
    return out;
}

// ─── A mutable JSON graph (the objects zod builds and shares by reference) ─

struct JObj;
struct JArr;
using JObjPtr = std::shared_ptr<JObj>;
using JArrPtr = std::shared_ptr<JArr>;

struct JVal {
    Value data;
    JObjPtr obj;
    JArrPtr arr;
    JVal() = default;
    JVal(Value v) : data(std::move(v)) {}
    JVal(JObjPtr o) : obj(std::move(o)) {}
    JVal(JArrPtr a) : arr(std::move(a)) {}
};

struct JArr {
    std::vector<JVal> items;
};

struct JObj {
    std::vector<std::pair<std::string, JVal>> entries;

    JVal* find(std::string_view key) {
        for (auto& e : entries) {
            if (e.first == key) return &e.second;
        }
        return nullptr;
    }
    bool has(std::string_view key) { return find(key) != nullptr; }
    void set(const std::string& key, JVal value) {
        if (JVal* v = find(key)) {
            *v = std::move(value);
            return;
        }
        if (!isArrayIndexKey(key)) {
            entries.emplace_back(key, std::move(value));
            return;
        }
        auto it = entries.begin();
        while (it != entries.end() && isArrayIndexKey(it->first) &&
               (it->first.size() < key.size() || (it->first.size() == key.size() && it->first < key))) {
            ++it;
        }
        entries.emplace(it, key, std::move(value));
    }
    void erase(std::string_view key) {
        entries.erase(std::remove_if(entries.begin(), entries.end(), [key](const auto& e) { return e.first == key; }), entries.end());
    }
};

JObjPtr copyOf(const JObj& o) { return std::make_shared<JObj>(o); }

// Object.assign-like: every key of `source` set on `target`, in order.
void assignProps(JObj& target, const JObj& source) {
    const auto entries = source.entries;  // `source` may be `target`
    for (const auto& [k, v] : entries) target.set(k, v);
}

Value toValue(const JVal& v) {
    if (v.obj) {
        Object o;
        for (const auto& [k, child] : v.obj->entries) o.set(k, toValue(child));
        return Value(std::move(o));
    }
    if (v.arr) {
        Array a;
        for (const JVal& child : v.arr->items) a.push_back(toValue(child));
        return Value(std::move(a));
    }
    return v.data;
}

std::string stringify(const JVal& v) { return json::write(toValue(v)); }

JObjPtr typeOnly(const char* type) {
    auto o = std::make_shared<JObj>();
    o->set("type", JVal(Value(type)));
    return o;
}

// compactTypeUnion: `anyOf: [{type: "a"}, {type: "b"}]` -> `type: ["a", "b"]`.
void compactTypeUnion(JObj& schema) {
    JVal* options = schema.find("anyOf");
    if (!options || !options->arr || options->arr->items.empty() || schema.has("type")) return;
    std::vector<std::string> types;
    for (JVal& option : options->arr->items) {
        if (!option.obj) return;
        compactTypeUnion(*option.obj);
        if (option.obj->entries.size() != 1 || option.obj->entries[0].first != "type") return;
        const JVal& type = option.obj->entries[0].second;
        std::vector<const JVal*> members;
        if (type.arr) {
            for (const JVal& m : type.arr->items) members.push_back(&m);
        } else {
            members.push_back(&type);
        }
        for (const JVal* m : members) {
            if (m->obj || m->arr || !m->data.isString()) return;
            if (std::find(types.begin(), types.end(), m->data.asString()) == types.end()) types.push_back(m->data.asString());
        }
    }
    schema.erase("anyOf");
    if (types.size() == 1) {
        schema.set("type", JVal(Value(types[0])));
    } else {
        auto arr = std::make_shared<JArr>();
        for (const std::string& t : types) arr->items.emplace_back(Value(t));
        schema.set("type", JVal(arr));
    }
}

// ─── zod's toJSONSchema, for Schema nodes ──────────────────────────────────

class JsonSchemaWriter {
public:
    enum class Metadata {
        /// lang-core's library schema: the registry, then tagSchemaId names.
        Library,
        /// z.toJSONSchema(schema, { metadata: registry }) for functions and actions.
        Registry,
    };

    JsonSchemaWriter(const AuthoredLibrary::Impl& lib, Metadata mode) : lib_(lib), mode_(mode) {
        // ACTION_DEFS and each library action's ref: the shapes lang-core registers.
        auto openUrlData = [] {
            return Schema::object({{"type", Schema::literal(Value("open_url"))}, {"url", Schema::string()}}).node();
        };
        auto toAssistantData = [] {
            return Schema::object({{"type", Schema::literal(Value("continue_conversation"))}, {"context", Schema::string().optional()}}).node();
        };
        actionExpression_ = Schema::unionOf({Schema(openUrlData()), Schema(toAssistantData()),
                                             Schema::object({{"type", Schema::string()},
                                                             {"params", Schema::record(Schema::string(), Schema::any()).optional()}})})
                                .node();
        openUrl_ = openUrlData();
        toAssistant_ = toAssistantData();
        for (const CallPtr& a : lib_.actions) {
            auto ref = std::make_shared<SchemaNode>();
            ref->kind = SchemaKind::Object;
            ref->keys = {"type", "params"};
            ref->children = {Schema::literal(Value(a->name)).node(), a->params};
            actionRefs_.emplace_back(a->name, ref);
        }
        for (const ComponentPtr& c : lib_.table->list) registered_.emplace(c->props.get(), c->name);
        const auto shadowed = [this](const char* name) { return lib_.table->find(name) != nullptr; };
        if (!shadowed("ActionExpression")) registered_.emplace(actionExpression_.get(), "ActionExpression");
        if (!shadowed("OpenUrl")) registered_.emplace(openUrl_.get(), "OpenUrl");
        if (!shadowed("ToAssistant")) registered_.emplace(toAssistant_.get(), "ToAssistant");
        for (const auto& [name, ref] : actionRefs_) registered_.emplace(ref.get(), name);
    }

    /// The JSON Schema of `root`, as `JSON.parse(JSON.stringify(z.toJSONSchema(root, ...)))`.
    Value write(const SchemaNode* root, const ComponentTable* table) {
        const SchemaNode* rootKey = process(root, table);
        if (!error_.empty()) return Value();
        extractDefs(rootKey);
        return finalize(rootKey);
    }

    const std::string& error() const { return error_; }

private:
    struct Seen {
        const SchemaNode* key = nullptr;
        JObjPtr schema = std::make_shared<JObj>();
        JObjPtr def;
        std::string defId;
        int count = 1;
        bool cycle = false;
        const SchemaNode* ref = nullptr;
        bool flattened = false;
    };

    Seen& seen(const SchemaNode* key) { return seen_[index_.find(key)->second]; }

    // What a node stands for: a component ref is the component's props, action() the one
    // ActionExpression schema, an action ref its registered shape.
    const SchemaNode* resolve(const SchemaNode* node, const ComponentTable* table, const ComponentTable*& childTable) {
        childTable = table;
        switch (node->kind) {
            case SchemaKind::Component: {
                const ComponentPtr c = table->find(node->ref);
                if (!c) {
                    error_ = "unknown component \"" + node->ref + "\"";
                    return nullptr;
                }
                return c->props.get();
            }
            case SchemaKind::ActionExpression: return actionExpression_.get();
            case SchemaKind::ActionRef:
                if (node->ref == "OpenUrl") return openUrl_.get();
                if (node->ref == "ToAssistant") return toAssistant_.get();
                for (const auto& [name, ref] : actionRefs_) {
                    if (name == node->ref) return ref.get();
                }
                error_ = "unknown action \"" + node->ref + "\"";
                return nullptr;
            default: return node;
        }
    }

    // metadataRegistry.get(schema)?.id
    std::string metadataId(const SchemaNode* key) {
        if (auto it = registered_.find(key); it != registered_.end()) return it->second;
        if (mode_ != Metadata::Library || key->jsonName.empty()) return {};
        const std::string& name = key->jsonName;
        if (lib_.table->find(name) || name == "ActionExpression" || name == "OpenUrl" || name == "ToAssistant" || lib_.isAction(name)) return {};
        auto owner = owners_.try_emplace(name, key).first;
        return owner->second == key ? name : std::string();
    }

    // processSchema(): returns the key of the seen entry.
    const SchemaNode* process(const SchemaNode* node, const ComponentTable* table) {
        if (!error_.empty()) return nullptr;
        const ComponentTable* childTable = nullptr;
        const SchemaNode* key = resolve(node, table, childTable);
        if (!key) return nullptr;
        if (auto it = index_.find(key); it != index_.end()) {
            Seen& s = seen_[it->second];
            ++s.count;
            if (std::find(path_.begin(), path_.end(), key) != path_.end()) s.cycle = true;
            return key;
        }
        index_.emplace(key, seen_.size());
        seen_.emplace_back();
        seen_.back().key = key;
        path_.push_back(key);
        runProcessor(key, childTable);
        path_.pop_back();
        if (!error_.empty()) return nullptr;
        const std::string id = metadataId(key);
        if (!id.empty()) seen(key).schema->set("id", JVal(Value(id)));
        return key;
    }

    JObjPtr processed(const SchemaNode* node, const ComponentTable* table) {
        const SchemaNode* key = process(node, table);
        return key ? seen(key).schema : std::make_shared<JObj>();
    }

    void runProcessor(const SchemaNode* n, const ComponentTable* table) {
        const JObjPtr json = seen(n).schema;
        switch (n->kind) {
            case SchemaKind::String: json->set("type", JVal(Value("string"))); break;
            case SchemaKind::Number: json->set("type", JVal(Value("number"))); break;
            case SchemaKind::Boolean: json->set("type", JVal(Value("boolean"))); break;
            case SchemaKind::Any:
            case SchemaKind::Component:
            case SchemaKind::ActionExpression:
            case SchemaKind::ActionRef: break;
            case SchemaKind::Enum: {
                if (n->values.empty()) {
                    json->set("not", JVal(std::make_shared<JObj>()));
                    break;
                }
                json->set("type", JVal(Value("string")));
                auto arr = std::make_shared<JArr>();
                for (const std::string& v : n->values) arr->items.emplace_back(Value(v));
                json->set("enum", JVal(arr));
                break;
            }
            case SchemaKind::Literal: {
                const Value& v = n->value;
                json->set("type", JVal(Value(v.isNull() ? "null" : js::typeOf(v))));
                json->set("const", JVal(v));
                break;
            }
            case SchemaKind::Array: {
                json->set("type", JVal(Value("array")));
                JObjPtr items = processed(n->children[0].get(), table);
                json->set("items", JVal(items));
                break;
            }
            case SchemaKind::Object: {
                json->set("type", JVal(Value("object")));
                auto props = std::make_shared<JObj>();
                json->set("properties", JVal(props));
                for (std::size_t i = 0; i < n->keys.size(); ++i) props->set(n->keys[i], JVal(processed(n->children[i].get(), table)));
                auto required = std::make_shared<JArr>();
                for (std::size_t i = 0; i < n->keys.size(); ++i) {
                    if (!optoutOptional(n->children[i].get())) required->items.emplace_back(Value(n->keys[i]));
                }
                if (!required->items.empty()) json->set("required", JVal(required));
                json->set("additionalProperties", JVal(Value(false)));
                break;
            }
            case SchemaKind::Union: {
                auto arr = std::make_shared<JArr>();
                for (const NodePtr& o : n->children) arr->items.emplace_back(processed(o.get(), table));
                json->set("anyOf", JVal(arr));
                break;
            }
            case SchemaKind::Record: {
                const SchemaNode* keyType = n->children[0].get();
                json->set("type", JVal(Value("object")));
                json->set("propertyNames", JVal(processed(keyType, table)));
                json->set("additionalProperties", JVal(processed(n->children[1].get(), table)));
                const SchemaNode* k = keyType;
                if (k->kind == SchemaKind::Enum || k->kind == SchemaKind::Literal) {
                    auto required = std::make_shared<JArr>();
                    if (k->kind == SchemaKind::Enum) {
                        for (const std::string& v : k->values) required->items.emplace_back(Value(v));
                    } else if (k->value.isString() || k->value.isNumber()) {
                        required->items.emplace_back(Value(js::toString(k->value)));
                    }
                    if (!required->items.empty()) json->set("required", JVal(required));
                }
                break;
            }
            case SchemaKind::Nullable: {
                JObjPtr inner = processed(n->children[0].get(), table);
                auto arr = std::make_shared<JArr>();
                arr->items.emplace_back(inner);
                arr->items.emplace_back(typeOnly("null"));
                json->set("anyOf", JVal(arr));
                break;
            }
            case SchemaKind::Optional: {
                const SchemaNode* inner = process(n->children[0].get(), table);
                if (inner) seen(n).ref = inner;
                break;
            }
            case SchemaKind::Default: {
                const SchemaNode* inner = process(n->children[0].get(), table);
                if (inner) seen(n).ref = inner;
                json->set("default", JVal(n->value));
                break;
            }
        }
    }

    void extractToDef(Seen& s, bool isRoot) {
        if (s.schema->has("$ref")) return;
        std::string ref;
        std::string defId;
        const JVal* id = s.schema->find("id");
        if (isRoot && !id) {
            ref = "#";
        } else {
            defId = id && id->data.isString() ? id->data.asString() : "__schema" + std::to_string(counter_++);
            std::string segment;
            for (char c : defId) {
                if (c == '~') {
                    segment += "~0";
                } else if (c == '/') {
                    segment += "~1";
                } else {
                    segment += c;
                }
            }
            ref = "#/$defs/" + segment;
        }
        s.def = copyOf(*s.schema);
        if (!defId.empty()) s.defId = defId;
        s.schema->entries.clear();
        s.schema->set("$ref", JVal(Value(ref)));
    }

    void extractDefs(const SchemaNode* rootKey) {
        for (Seen& s : seen_) {
            if (s.key == rootKey) {
                extractToDef(s, true);
                continue;
            }
            if (!metadataId(s.key).empty() || s.cycle) extractToDef(s, false);
        }
    }

    void flattenRef(Seen& s) {
        if (s.flattened) return;
        s.flattened = true;
        const JObjPtr schema = s.def ? s.def : s.schema;
        const JObj cached = *schema;
        if (!s.ref) return;
        Seen& refSeen = seen(s.ref);
        flattenRef(refSeen);
        const JObjPtr refSchema = refSeen.schema;
        assignProps(*schema, *refSchema);
        assignProps(*schema, cached);
        if (refSchema->has("$ref") && refSeen.def) {
            std::vector<std::string> keys;
            for (const auto& e : schema->entries) keys.push_back(e.first);
            for (const std::string& key : keys) {
                if (key == "$ref" || key == "allOf") continue;
                JVal* mine = schema->find(key);
                JVal* theirs = refSeen.def->find(key);
                if (mine && theirs && stringify(*mine) == stringify(*theirs)) schema->erase(key);
            }
        }
    }

    Value finalize(const SchemaNode* rootKey) {
        for (auto it = seen_.rbegin(); it != seen_.rend(); ++it) flattenRef(*it);
        for (Seen& s : seen_) compactTypeUnion(s.def ? *s.def : *s.schema);
        Seen& root = seen(rootKey);
        auto result = std::make_shared<JObj>();
        result->set("$schema", JVal(Value("https://json-schema.org/draft/2020-12/schema")));
        assignProps(*result, !root.defId.empty() ? *root.schema : (root.def ? *root.def : *root.schema));
        const std::string rootId = metadataId(rootKey);
        if (!rootId.empty()) {
            if (JVal* id = result->find("id"); id && id->data.isString() && id->data.asString() == rootId) result->erase("id");
        }
        auto defs = std::make_shared<JObj>();
        for (Seen& s : seen_) {
            if (!s.def || s.defId.empty()) continue;
            if (JVal* id = s.def->find("id"); id && id->data.isString() && id->data.asString() == s.defId) s.def->erase("id");
            defs->set(s.defId, JVal(s.def));
        }
        if (!defs->entries.empty()) result->set("$defs", JVal(defs));
        return toValue(JVal(result));
    }

    const AuthoredLibrary::Impl& lib_;
    Metadata mode_;
    NodePtr actionExpression_;
    NodePtr openUrl_;
    NodePtr toAssistant_;
    std::vector<std::pair<std::string, NodePtr>> actionRefs_;
    std::unordered_map<const SchemaNode*, std::string> registered_;
    std::unordered_map<std::string, const SchemaNode*> owners_;
    std::vector<Seen> seen_;
    std::unordered_map<const SchemaNode*, std::size_t> index_;
    std::vector<const SchemaNode*> path_;
    int counter_ = 0;
    std::string error_;
};

// ─── Validation of refs (createLibrary resolves objects; here names must resolve) ─

std::string checkRefs(const SchemaNode* n, const ComponentTable& table, const AuthoredLibrary::Impl& lib,
                      std::unordered_set<const SchemaNode*>& visited) {
    if (!visited.insert(n).second) return {};
    if (n->kind == SchemaKind::Component) {
        return table.find(n->ref) ? std::string() : "unknown component \"" + n->ref + "\" in a schema";
    }
    if (n->kind == SchemaKind::ActionRef) {
        if (n->ref == "OpenUrl" || n->ref == "ToAssistant" || lib.isAction(n->ref)) return {};
        return "unknown action \"" + n->ref + "\" in a schema";
    }
    for (const NodePtr& c : n->children) {
        std::string e = checkRefs(c.get(), table, lib, visited);
        if (!e.empty()) return e;
    }
    return {};
}

CallPtr makeCall(const std::string& name, const std::string& description, const Shape& params, const std::optional<Schema>& returns,
                 const TablePtr& table) {
    auto call = std::make_shared<Call>();
    call->name = name;
    call->description = description;
    call->params = shapeNode(params);
    if (returns) call->returns = returns->node();
    call->table = table;
    return call;
}

ComponentPtr makeComponent(const ComponentDefinition& def) {
    auto c = std::make_shared<Component>();
    c->name = def.name;
    c->description = def.description;
    c->props = shapeNode(def.props);
    return c;
}

// createLibrary(): the checks, in lang-core's order, on a library that is otherwise complete.
std::string finish(AuthoredLibrary::Impl& lib) {
    if (lib.root && !lib.table->find(*lib.root)) {
        std::string available;
        for (std::size_t i = 0; i < lib.table->list.size(); ++i) available += (i ? ", " : "") + lib.table->list[i]->name;
        return "[createLibrary] Root component \"" + *lib.root + "\" was not found in components. Available components: " + available;
    }
    std::vector<std::string> names;
    for (const ComponentPtr& c : lib.table->list) names.push_back(c->name);
    auto claim = [&names](const char* kind, const std::string& name) -> std::string {
        if (isBuiltinCall(name) || isReservedCall(name) || std::find(names.begin(), names.end(), name) != names.end()) {
            return std::string("[createLibrary] ") + kind + " \"" + name +
                   "\" collides with a built-in, component, function, or action of the same name. Rename it.";
        }
        names.push_back(name);
        return {};
    };
    for (const CallPtr& f : lib.functions) {
        if (std::string e = claim("Function", f->name); !e.empty()) return e;
    }
    for (const CallPtr& a : lib.actions) {
        if (std::string e = claim("Action", a->name); !e.empty()) return e;
    }
    std::unordered_set<const SchemaNode*> visited;
    for (const ComponentPtr& c : lib.table->list) {
        if (std::string e = checkRefs(c->props.get(), *lib.table, lib, visited); !e.empty()) return c->name + ": " + e;
    }
    for (const auto* calls : {&lib.functions, &lib.actions}) {
        for (const CallPtr& call : *calls) {
            std::unordered_set<const SchemaNode*> seenNodes;
            std::string e = checkRefs(call->params.get(), *call->table, lib, seenNodes);
            if (e.empty() && call->returns) e = checkRefs(call->returns.get(), *call->table, lib, seenNodes);
            if (!e.empty()) return call->name + ": " + e;
        }
    }
    return {};
}

std::shared_ptr<const AuthoredLibrary> wrapImpl(AuthoredLibrary::Impl impl) {
    return std::make_shared<const AuthoredLibrary>(std::make_shared<const AuthoredLibrary::Impl>(std::move(impl)));
}

// ─── extend (extend.ts) ────────────────────────────────────────────────────

struct Extender {
    const AuthoredLibrary::Impl& base;
    // byName after the verbs, in order; fromBase marks components taken over unchanged.
    std::vector<ComponentPtr> byName;
    std::vector<bool> fromBase;
    std::vector<std::pair<std::string, std::vector<std::string>>> slotRequests;
    std::vector<std::string> overridden;
    std::vector<std::string> removed;
    std::string error;

    static bool has(const std::vector<std::string>& list, const std::string& n) {
        return std::find(list.begin(), list.end(), n) != list.end();
    }
    long indexOf(const std::string& name) const {
        for (std::size_t i = 0; i < byName.size(); ++i) {
            if (byName[i]->name == name) return static_cast<long>(i);
        }
        return -1;
    }
    bool fail(const std::string& message) {
        if (error.empty()) error = "[extend] " + message;
        return false;
    }

    bool applyVerbs(const LibraryExtension& ext) {
        for (const ComponentPtr& c : base.table->list) {
            byName.push_back(c);
            fromBase.push_back(true);
        }
        std::vector<std::string> touched;
        auto put = [&](const ComponentPtr& c) {
            const long at = indexOf(c->name);
            if (at >= 0) {
                byName[static_cast<std::size_t>(at)] = c;
                fromBase[static_cast<std::size_t>(at)] = false;
            } else {
                byName.push_back(c);
                fromBase.push_back(false);
            }
            touched.push_back(c->name);
        };
        for (const LibraryExtension::Addition& a : ext.add) {
            const std::string& name = a.component.name;
            if (indexOf(name) >= 0) return fail("Component \"" + name + "\" already exists. Use override.");
            if (a.slots && a.slots->empty()) return fail("\"slots\" for \"" + name + "\" is empty. Omit it to only list it.");
            put(makeComponent(a.component));
            if (a.slots) slotRequests.emplace_back(name, *a.slots);
        }
        for (const ComponentDefinition& def : ext.overrides) {
            if (indexOf(def.name) < 0) return fail("Cannot override \"" + def.name + "\": not in the library. Use add.");
            if (has(overridden, def.name)) return fail("Component \"" + def.name + "\" is overridden twice.");
            overridden.push_back(def.name);
            put(makeComponent(def));
        }
        for (const std::string& name : ext.remove) {
            if (!has(removed, name)) removed.push_back(name);
        }
        for (const std::string& name : removed) {
            if (has(touched, name)) return fail("Cannot remove \"" + name + "\": it is added or overridden in the same call.");
            const long at = indexOf(name);
            if (at < 0) return fail("Cannot remove \"" + name + "\": not in the library.");
            byName.erase(byName.begin() + at);
            fromBase.erase(fromBase.begin() + at);
            if (base.root && name == *base.root) return fail("Cannot remove \"" + name + "\": it is the library root.");
        }
        return true;
    }

    // A content slot: a union holding components, maybe optional or in an array.
    static const SchemaNode* slotUnion(const SchemaNode* schema) {
        const SchemaNode* inner = unwrap(schema);
        if (inner->kind == SchemaKind::Array) return slotUnion(inner->children[0].get());
        if (inner->kind != SchemaKind::Union) return nullptr;
        for (const NodePtr& o : inner->children) {
            if (o->kind == SchemaKind::Component) return inner;
        }
        return nullptr;
    }

    std::vector<std::string> contentSlots() const {
        std::vector<std::string> slots;
        for (const ComponentPtr& c : byName) {
            for (std::size_t i = 0; i < c->props->keys.size(); ++i) {
                if (slotUnion(c->props->children[i].get())) slots.push_back(c->name + "." + c->props->keys[i]);
            }
        }
        return slots;
    }

    bool resolveSlot(const std::string& slot, const std::string& name, const std::vector<std::string>& slots, std::string& path) {
        if (has(slots, slot)) {
            path = slot;
            return true;
        }
        const std::string parent = slot.substr(0, slot.find('.'));
        std::vector<std::string> candidates;
        for (const std::string& s : slots) {
            if (s.compare(0, parent.size() + 1, parent + ".") == 0) candidates.push_back(s);
        }
        if (slot.find('.') == std::string::npos && candidates.size() == 1) {
            path = candidates[0];
            return true;
        }
        const std::string what = "Slot \"" + slot + "\" for \"" + name + "\"";
        if (indexOf(parent) < 0) return fail(what + ": \"" + parent + "\" is not in the library.");
        if (candidates.empty()) {
            return fail(what + ": \"" + parent +
                        "\" has no content slot. A content slot is a prop whose type is a union of components, or an optional or array of such a union; a single component type (z.array(A.ref), A.ref.optional()) is not one. Declare the prop as a union, such as z.array(z.union([A.ref, B.ref])).");
        }
        std::string list;
        for (std::size_t i = 0; i < candidates.size(); ++i) list += (i ? ", " : "") + candidates[i];
        return fail(what + " must be one content slot. Candidates: " + list + ".");
    }

    // Component refs inside a schema, stopping at each component.
    static void nestedComponents(const SchemaNode* n, std::vector<std::string>& found, std::unordered_set<const SchemaNode*>& visited) {
        if (n->kind == SchemaKind::Component) {
            if (!has(found, n->ref)) found.push_back(n->ref);
            return;
        }
        if (!visited.insert(n).second) return;
        for (const NodePtr& c : n->children) nestedComponents(c.get(), found, visited);
    }

    // Whether a ref to `name` inside component `i` points at an object extend() replaces.
    bool stale(std::size_t i, const std::string& name) const { return has(removed, name) || (fromBase[i] && has(overridden, name)); }

    struct Slot {
        std::string path;
        const SchemaNode* union_ = nullptr;
        std::vector<std::string> added;
    };

    struct Rebound {
        NodePtr node;
        bool changed = false;
    };

    Rebound rebind(const NodePtr& schema, std::size_t owner, const Slot& slot, const std::vector<std::string>& rebuilt,
                   std::unordered_map<const SchemaNode*, Rebound>& memo) {
        if (!error.empty()) return {schema, false};
        if (schema->kind == SchemaKind::Component) {
            if (has(removed, schema->ref)) {
                fail("Cannot remove \"" + schema->ref + "\": it is the only type allowed in " + slot.path + ".");
                return {schema, false};
            }
            return {schema, has(rebuilt, schema->ref) || stale(owner, schema->ref)};
        }
        if (auto it = memo.find(schema.get()); it != memo.end()) return it->second;
        memo[schema.get()] = {schema, false};
        bool holdsComponents = false;
        if (schema->kind == SchemaKind::Union) {
            for (const NodePtr& o : schema->children) holdsComponents = holdsComponents || o->kind == SchemaKind::Component;
        }
        std::vector<NodePtr> children;
        bool changed = false;
        if (holdsComponents) {
            for (const NodePtr& o : schema->children) {
                if (o->kind == SchemaKind::Component && has(removed, o->ref)) {
                    changed = true;
                    continue;
                }
                Rebound r = rebind(o, owner, slot, rebuilt, memo);
                changed = changed || r.changed;
                children.push_back(r.node);
            }
            if (schema.get() == slot.union_) {
                for (const std::string& name : slot.added) {
                    bool kept = false;
                    for (const NodePtr& c : children) kept = kept || (c->kind == SchemaKind::Component && c->ref == name);
                    if (kept) continue;
                    children.push_back(Schema::component(name).node());
                    changed = true;
                }
            }
            if (children.empty()) {
                const SchemaNode* first = schema->children[0].get();
                fail("Cannot remove \"" + (first->kind == SchemaKind::Component ? first->ref : std::string("undefined")) +
                     "\": it is the only type allowed in " + slot.path + ".");
            }
        } else {
            for (const NodePtr& c : schema->children) {
                Rebound r = rebind(c, owner, slot, rebuilt, memo);
                changed = changed || r.changed;
                children.push_back(r.node);
            }
        }
        Rebound out{schema, false};
        if (changed) {
            // zod's clone keeps the prompt name, the action tag and the reactive mark, not the $defs name
            auto copy = std::make_shared<SchemaNode>(*schema);
            copy->children = std::move(children);
            copy->jsonName.clear();
            out = {copy, true};
        }
        memo[schema.get()] = out;
        return out;
    }

    bool rebuild(std::vector<ComponentPtr>& final) {
        const std::vector<std::string> slots = contentSlots();
        std::vector<std::pair<std::string, std::vector<std::string>>> placements;
        for (const auto& [name, requested] : slotRequests) {
            for (const std::string& slot : requested) {
                std::string path;
                if (!resolveSlot(slot, name, slots, path)) return false;
                auto it = std::find_if(placements.begin(), placements.end(), [&path](const auto& p) { return p.first == path; });
                if (it == placements.end()) {
                    placements.emplace_back(path, std::vector<std::string>{name});
                } else if (!has(it->second, name)) {
                    it->second.push_back(name);
                }
            }
        }
        // findRebuilt
        std::vector<std::vector<std::string>> nested(byName.size());
        for (std::size_t i = 0; i < byName.size(); ++i) {
            std::unordered_set<const SchemaNode*> visited;
            for (const NodePtr& p : byName[i]->props->children) nestedComponents(p.get(), nested[i], visited);
        }
        std::vector<std::string> rebuilt;
        for (const ComponentPtr& c : byName) {
            for (const auto& p : placements) {
                if (p.first.substr(0, p.first.find('.')) == c->name && !has(rebuilt, c->name)) rebuilt.push_back(c->name);
            }
        }
        for (std::size_t i = 0; i < byName.size(); ++i) {
            for (const std::string& n : nested[i]) {
                if (stale(i, n) && !has(rebuilt, byName[i]->name)) rebuilt.push_back(byName[i]->name);
            }
        }
        for (bool grew = true; grew;) {
            grew = false;
            for (std::size_t i = 0; i < byName.size(); ++i) {
                if (has(rebuilt, byName[i]->name)) continue;
                for (const std::string& n : nested[i]) {
                    if (has(rebuilt, n)) {
                        rebuilt.push_back(byName[i]->name);
                        grew = true;
                        break;
                    }
                }
            }
        }
        final = byName;
        for (const std::string& name : rebuilt) {
            const std::size_t i = static_cast<std::size_t>(indexOf(name));
            const ComponentPtr& comp = byName[i];
            auto props = std::make_shared<SchemaNode>(*comp->props);
            for (std::size_t k = 0; k < comp->props->keys.size(); ++k) {
                Slot slot;
                slot.path = name + "." + comp->props->keys[k];
                slot.union_ = slotUnion(comp->props->children[k].get());
                for (const auto& p : placements) {
                    if (p.first == slot.path) slot.added = p.second;
                }
                std::unordered_map<const SchemaNode*, Rebound> memo;
                props->children[k] = rebind(comp->props->children[k], i, slot, rebuilt, memo).node;
                if (!error.empty()) return false;
            }
            auto copy = std::make_shared<Component>(*comp);
            copy->props = props;
            final[i] = copy;
        }
        return true;
    }
};

}  // namespace

// ─── AuthoredLibrary ───────────────────────────────────────────────────────

AuthoredLibrary::Result AuthoredLibrary::create(const LibraryDefinition& definition) {
    Impl lib;
    auto table = std::make_shared<ComponentTable>();
    for (const ComponentDefinition& def : definition.components) {
        ComponentPtr c = makeComponent(def);
        auto it = std::find_if(table->list.begin(), table->list.end(), [&def](const ComponentPtr& e) { return e->name == def.name; });
        if (it != table->list.end()) {
            *it = c;  // a JavaScript record: the last definition wins, in the first one's place
        } else {
            table->list.push_back(c);
        }
    }
    lib.table = table;
    lib.groups = definition.componentGroups;
    for (const FunctionDefinition& f : definition.functions) lib.functions.push_back(makeCall(f.name, f.description, f.params, f.returns, table));
    for (const ActionDefinition& a : definition.actions) lib.actions.push_back(makeCall(a.name, a.description, a.params, std::nullopt, table));
    lib.root = definition.root;
    lib.id = definition.id;
    if (std::string e = finish(lib); !e.empty()) return {nullptr, e};
    return {wrapImpl(std::move(lib)), {}};
}

AuthoredLibrary::Result AuthoredLibrary::extend(const LibraryExtension& extension) const {
    Extender ext{*impl_, {}, {}, {}, {}, {}, {}};
    if (!ext.applyVerbs(extension)) return {nullptr, ext.error};
    // functions and actions added here refer to the components as they stand after the verbs
    auto verbTable = std::make_shared<ComponentTable>();
    verbTable->list = ext.byName;
    for (const ComponentPtr& c : impl_->table->list) {
        if (Extender::has(ext.removed, c->name)) verbTable->list.push_back(c);
    }
    std::vector<ComponentPtr> final;
    if (!ext.rebuild(final)) return {nullptr, ext.error};

    Impl lib;
    auto table = std::make_shared<ComponentTable>();
    table->list = std::move(final);
    lib.table = table;
    if (impl_->groups) {
        std::vector<ComponentGroup> groups;
        for (const ComponentGroup& g : *impl_->groups) {
            ComponentGroup kept = g;
            kept.components.clear();
            for (const std::string& n : g.components) {
                if (!Extender::has(ext.removed, n)) kept.components.push_back(n);
            }
            if (!kept.components.empty()) groups.push_back(std::move(kept));
        }
        lib.groups = std::move(groups);
    }
    lib.functions = impl_->functions;
    for (const FunctionDefinition& f : extension.functions) lib.functions.push_back(makeCall(f.name, f.description, f.params, f.returns, verbTable));
    lib.actions = impl_->actions;
    for (const ActionDefinition& a : extension.actions) lib.actions.push_back(makeCall(a.name, a.description, a.params, std::nullopt, verbTable));
    lib.root = impl_->root;
    if (std::string e = finish(lib); !e.empty()) return {nullptr, e};
    return {wrapImpl(std::move(lib)), {}};
}

namespace {

Value callSpecs(const std::vector<CallPtr>& calls) {
    Object out;
    for (const CallPtr& c : calls) {
        Object entry;
        entry.set("signature", Value(schemaSignature(c->name, c->params.get(), c->returns.get())));
        entry.set("description", Value(c->description));
        out.set(c->name, Value(std::move(entry)));
    }
    return Value(std::move(out));
}

Value componentSpecs(const AuthoredLibrary::Impl& lib) {
    Object out;
    for (const ComponentPtr& c : lib.table->list) {
        Object entry;
        entry.set("signature", Value(schemaSignature(c->name, c->props.get(), nullptr)));
        entry.set("description", Value(c->description));
        out.set(c->name, Value(std::move(entry)));
    }
    return Value(std::move(out));
}

Value groupsValue(const std::vector<ComponentGroup>& groups) {
    Array out;
    for (const ComponentGroup& g : groups) {
        Object o;
        o.set("name", Value(g.name));
        Array comps;
        for (const std::string& c : g.components) comps.emplace_back(c);
        o.set("components", Value(std::move(comps)));
        if (g.notes) {
            Array notes;
            for (const std::string& n : *g.notes) notes.emplace_back(n);
            o.set("notes", Value(std::move(notes)));
        }
        out.emplace_back(std::move(o));
    }
    return Value(std::move(out));
}

// toCallJSONSchema(): z.toJSONSchema(schema, { metadata: registry }) without $schema and $defs.
Value callJsonSchema(const AuthoredLibrary::Impl& lib, const SchemaNode* schema, const ComponentTable* table) {
    JsonSchemaWriter writer(lib, JsonSchemaWriter::Metadata::Registry);
    Value full = writer.write(schema, table);
    Object rest;
    if (full.isObject()) {
        for (const auto& [k, v] : full.asObject()) {
            if (k != "$schema" && k != "$defs") rest.set(k, v);
        }
    }
    return Value(std::move(rest));
}

Value callSchemas(const AuthoredLibrary::Impl& lib, const std::vector<CallPtr>& calls) {
    Object out;
    for (const CallPtr& c : calls) {
        Object entry;
        entry.set("description", Value(c->description));
        entry.set("params", callJsonSchema(lib, c->params.get(), c->table.get()));
        if (c->returns) entry.set("returns", callJsonSchema(lib, c->returns.get(), c->table.get()));
        out.set(c->name, Value(std::move(entry)));
    }
    return Value(std::move(out));
}

Value buildJsonSchema(const AuthoredLibrary::Impl& lib) {
    // zObject({ Name: props, ... }) over every component
    SchemaNode combined;
    combined.kind = SchemaKind::Object;
    for (const ComponentPtr& c : lib.table->list) {
        combined.keys.push_back(c->name);
        combined.children.push_back(Schema::component(c->name).node());
    }
    JsonSchemaWriter writer(lib, JsonSchemaWriter::Metadata::Library);
    Value schema = writer.write(&combined, lib.table.get());
    if (!schema.isObject()) return schema;
    Object out = schema.asObject();
    if (const Value* defs = out.find("$defs"); defs && defs->isObject()) {
        Object d = defs->asObject();
        for (const ComponentPtr& c : lib.table->list) {
            const Value* def = d.find(c->name);
            if (!def || !def->isObject() || c->description.empty()) continue;
            Object withDescription = def->asObject();
            withDescription.set("description", Value(c->description));
            d.set(c->name, Value(std::move(withDescription)));
        }
        out.set("$defs", Value(std::move(d)));
    }
    if (!lib.functions.empty()) out.set("functions", callSchemas(lib, lib.functions));
    if (!lib.actions.empty()) out.set("actions", callSchemas(lib, lib.actions));
    return Value(std::move(out));
}

}  // namespace

Value AuthoredLibrary::toJsonSchema() const { return buildJsonSchema(*impl_); }

Value AuthoredLibrary::toSpec() const {
    Object spec;
    if (impl_->root) spec.set("root", Value(*impl_->root));
    spec.set("components", componentSpecs(*impl_));
    if (impl_->groups) spec.set("componentGroups", groupsValue(*impl_->groups));
    if (!impl_->functions.empty()) spec.set("functions", callSpecs(impl_->functions));
    if (!impl_->actions.empty()) spec.set("actions", callSpecs(impl_->actions));
    spec.set("schema", buildJsonSchema(*impl_));
    if (impl_->id) spec.set("id", Value(*impl_->id));
    return Value(std::move(spec));
}

std::string AuthoredLibrary::toSpecJson(int indent) const {
    json::WriteOptions options;
    options.indent = indent;
    return json::write(toSpec(), options);
}

std::string AuthoredLibrary::prompt(const PromptOptions& options) const {
    Object spec;
    if (impl_->root) spec.set("root", Value(*impl_->root));
    spec.set("components", componentSpecs(*impl_));
    if (impl_->groups) spec.set("componentGroups", groupsValue(*impl_->groups));
    if (!impl_->functions.empty()) spec.set("functions", callSpecs(impl_->functions));
    if (!impl_->actions.empty()) spec.set("actions", callSpecs(impl_->actions));
    return generateSystemPrompt(Value(std::move(spec)), options);
}

std::shared_ptr<Library> AuthoredLibrary::toLibrary() const { return Library::fromSpec(toSpec()).library; }

std::string AuthoredLibrary::signature(const std::string& name) const {
    if (ComponentPtr c = impl_->table->find(name)) return schemaSignature(c->name, c->props.get(), nullptr);
    for (const auto* calls : {&impl_->functions, &impl_->actions}) {
        for (const CallPtr& call : *calls) {
            if (call->name == name) return schemaSignature(call->name, call->params.get(), call->returns.get());
        }
    }
    return {};
}

// ─── LibraryBuilder ────────────────────────────────────────────────────────

ComponentGroup& LibraryBuilder::group(const std::string& name) {
    if (!definition_.componentGroups) definition_.componentGroups.emplace();
    for (ComponentGroup& g : *definition_.componentGroups) {
        if (g.name == name) return g;
    }
    definition_.componentGroups->push_back(ComponentGroup{name, {}, std::nullopt});
    return definition_.componentGroups->back();
}

LibraryBuilder& LibraryBuilder::component(std::string name, std::string description, Shape props, const std::string& groupName) {
    if (!groupName.empty()) group(groupName).components.push_back(name);
    definition_.components.push_back(ComponentDefinition{std::move(name), std::move(description), std::move(props)});
    return *this;
}

LibraryBuilder& LibraryBuilder::function(std::string name, std::string description, Shape params, std::optional<Schema> returns) {
    definition_.functions.push_back(FunctionDefinition{std::move(name), std::move(description), std::move(params), std::move(returns)});
    return *this;
}

LibraryBuilder& LibraryBuilder::action(std::string name, std::string description, Shape params) {
    definition_.actions.push_back(ActionDefinition{std::move(name), std::move(description), std::move(params)});
    return *this;
}

LibraryBuilder& LibraryBuilder::groupNotes(const std::string& groupName, std::vector<std::string> notes) {
    ComponentGroup& g = group(groupName);
    if (!g.notes) g.notes.emplace();
    for (std::string& n : notes) g.notes->push_back(std::move(n));
    return *this;
}

LibraryBuilder& LibraryBuilder::root(std::string name) {
    definition_.root = std::move(name);
    return *this;
}

LibraryBuilder& LibraryBuilder::id(std::string value) {
    definition_.id = std::move(value);
    return *this;
}

}  // namespace ashlar
