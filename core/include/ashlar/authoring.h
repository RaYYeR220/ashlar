#pragma once

// Libraries authored in code: the C++ counterpart of lang-core's defineComponent,
// defineFunction, defineAction, createLibrary and library.extend(). A host defines its own
// components (an Unreal viewport, an actor picker) with typed props and gets, without Node:
//
//   - the LibrarySpec (`toSpec()`), byte for byte what lang-core's `library.toSpec()` writes for
//     the same library defined with zod, JSON Schema included;
//   - the system prompt (`prompt()`), byte for byte what `library.prompt()` writes;
//   - a runtime Library (`toLibrary()`) for parsing and rendering.
//
// A Schema is the zod schema of a prop, parameter or return type. Copies share one immutable
// node, so a copy is the same type: where lang-core tells types apart by identity (a named type
// is written to `$defs` once; another type with the same name stays inline), so does this.

#include <ashlar/export.h>
#include <ashlar/library.h>
#include <ashlar/prompt.h>
#include <ashlar/value.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ashlar {

namespace detail {
struct SchemaNode;
}

class ASHLAR_API Schema {
public:
    /// `z.any()`.
    Schema();

    static Schema string();
    static Schema number();
    static Schema boolean();
    static Schema any();
    /// `z.enum([...])`, printed `"a" | "b"`.
    static Schema enumOf(std::vector<std::string> values);
    /// `z.literal(v)` for a string, number, boolean or null.
    static Schema literal(Value value);
    static Schema array(Schema element);
    /// `z.object({...})`. Key order is the positional order (array-index keys first, as in JavaScript).
    static Schema object(std::vector<std::pair<std::string, Schema>> shape);
    static Schema unionOf(std::vector<Schema> options);
    /// `z.record(key, value)`; the key is a string, enum or literal schema.
    static Schema record(Schema key, Schema value);
    /// A component of the library, by name (`Card.ref`). Lets a component refer to itself or to
    /// one defined later.
    static Schema component(std::string name);
    /// `action()`: a prop that takes any action, printed `ActionExpression`.
    static Schema action();
    /// A slot that takes only this step: `steps.OpenUrl.ref`, `steps.ToAssistant.ref`, or a
    /// library action's `ref`. Printed `@Name`; put several in unionOf().
    static Schema actionRef(std::string name);

    Schema optional() const;
    Schema nullable() const;
    /// `.default(value)`: required in the JSON Schema, optional in a program.
    Schema withDefault(Value value) const;
    /// `reactive()`: a two-way binding prop, printed `$binding<type>`.
    Schema bindable() const;
    /// `tagSchemaId(type, name)`: signatures print `name`, and the library's JSON Schema writes
    /// the type to `$defs` once (unless the name belongs to a component or an action).
    Schema named(std::string name) const;

    explicit Schema(std::shared_ptr<const detail::SchemaNode> node) : node_(std::move(node)) {}
    const std::shared_ptr<const detail::SchemaNode>& node() const noexcept { return node_; }

private:
    std::shared_ptr<const detail::SchemaNode> node_;
};

/// Props or parameters in positional order.
using Shape = std::vector<std::pair<std::string, Schema>>;

/// `defineComponent({ name, description, props })`.
struct ASHLAR_API ComponentDefinition {
    std::string name;
    std::string description;
    Shape props;
};

/// `defineFunction({ name, description, params, returns })`. The host implements it with
/// `Library::setFunction` on the runtime library.
struct ASHLAR_API FunctionDefinition {
    std::string name;
    std::string description;
    Shape params;
    std::optional<Schema> returns;
};

/// `defineAction({ name, description, params })`. Delivered to `onAction`.
struct ASHLAR_API ActionDefinition {
    std::string name;
    std::string description;
    Shape params;
};

struct ASHLAR_API ComponentGroup {
    std::string name;
    std::vector<std::string> components;
    std::optional<std::vector<std::string>> notes;
};

/// `createLibrary({ components, componentGroups, functions, actions, root, id })`.
struct ASHLAR_API LibraryDefinition {
    std::vector<ComponentDefinition> components;
    std::optional<std::vector<ComponentGroup>> componentGroups;
    std::vector<FunctionDefinition> functions;
    std::vector<ActionDefinition> actions;
    std::optional<std::string> root;
    std::optional<std::string> id;
};

/// `library.extend({ components: { add, override, remove }, functions: { add }, actions: { add } })`.
struct ASHLAR_API LibraryExtension {
    struct Addition {
        ComponentDefinition component;
        /// "Parent.prop", or "Parent" when the parent has one content slot: the new component
        /// joins that prop's union of components. Unset: only listed.
        std::optional<std::vector<std::string>> slots;
    };
    std::vector<Addition> add;
    /// Replacements by name; every prop that took the old one takes the new one.
    std::vector<ComponentDefinition> overrides;
    /// Dropped from the list, from every union of components and from componentGroups.
    std::vector<std::string> remove;
    std::vector<FunctionDefinition> functions;
    std::vector<ActionDefinition> actions;
};

class ASHLAR_API AuthoredLibrary {
public:
    struct Result {
        std::shared_ptr<const AuthoredLibrary> library;
        /// Set where lang-core throws (an unknown root, a name collision, a bad extension).
        std::string error;
        bool ok() const noexcept { return library != nullptr; }
    };

    static Result create(const LibraryDefinition& definition);
    /// A new library; this one is unchanged. Like lang-core, the result has no `id`.
    Result extend(const LibraryExtension& extension) const;

    /// `library.toSpec()`: `{root, components, componentGroups, functions, actions, schema, id}`.
    Value toSpec() const;
    /// `JSON.stringify(library.toSpec(), null, indent)`.
    std::string toSpecJson(int indent = 2) const;
    /// `library.toJSONSchema()`.
    Value toJsonSchema() const;
    /// `library.prompt(options)`, the same as generateSystemPrompt(toSpec(), options).
    std::string prompt(const PromptOptions& options = {}) const;
    /// A runtime library for the parser and renderer (Library::fromSpec(toSpec())).
    std::shared_ptr<Library> toLibrary() const;

    /// The prompt signature of a component, function or action (`Name(a: T, b?: U) → R`);
    /// empty when there is none by that name.
    std::string signature(const std::string& name) const;

    struct Impl;
    explicit AuthoredLibrary(std::shared_ptr<const Impl> impl) : impl_(std::move(impl)) {}

private:
    std::shared_ptr<const Impl> impl_;
};

/// A fluent way to fill a LibraryDefinition:
///
///   auto vec3 = Schema::object({{"x", Schema::number()}, {"y", Schema::number()}, {"z", Schema::number()}}).named("Vec3");
///   auto result = LibraryBuilder()
///       .component("Viewport", "Renders a 3D asset.", {{"asset", Schema::string()}, {"at", vec3.optional()}}, "Scene")
///       .function("Distance", "Distance between two points.", {{"a", vec3}, {"b", vec3}}, Schema::number())
///       .action("SpawnActor", "Spawn an actor into the level.", {{"class", Schema::string()}})
///       .root("Stack")
///       .build();
class ASHLAR_API LibraryBuilder {
public:
    /// Adds a component; with `group`, also lists it in that component group (created on first use).
    LibraryBuilder& component(std::string name, std::string description, Shape props, const std::string& group = {});
    LibraryBuilder& function(std::string name, std::string description, Shape params, std::optional<Schema> returns = std::nullopt);
    LibraryBuilder& action(std::string name, std::string description, Shape params);
    /// Adds notes under a group (created on first use).
    LibraryBuilder& groupNotes(const std::string& group, std::vector<std::string> notes);
    LibraryBuilder& root(std::string name);
    LibraryBuilder& id(std::string id);

    const LibraryDefinition& definition() const noexcept { return definition_; }
    AuthoredLibrary::Result build() const { return AuthoredLibrary::create(definition_); }

private:
    ComponentGroup& group(const std::string& name);
    LibraryDefinition definition_;
};

}  // namespace ashlar
