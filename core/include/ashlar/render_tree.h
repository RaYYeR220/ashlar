#pragma once

// The evaluated tree as a renderer consumes it: every element with a stable key and what
// changed since the previous render.

#include <ashlar/errors.h>
#include <ashlar/export.h>
#include <ashlar/value.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ashlar {

/// What a widget keeps of its node across renders. Owned and immutable: it stays valid after
/// the RenderTree that produced it is gone, and copying the shared_ptr is the whole cost.
struct ASHLAR_API NodeSnapshot {
    std::string key;
    /// The element as a Value of kind Element: type name, statement and component ids, and
    /// the evaluated props. It shares the tree's immutable payload.
    Value element;
    /// The keys of the child nodes, in prop order.
    std::vector<std::string> childKeys;

    /// The component name ("" when the snapshot holds no element).
    std::string_view typeName() const noexcept;
    /// The evaluated props, or null when the snapshot holds no element.
    const Object* props() const noexcept;
    /// One evaluated prop, or null when absent.
    const Value* prop(std::string_view name) const noexcept;
};

struct ASHLAR_API RenderNode {
    /// Stable identity across renders, for reconciliation: the parent's key, the prop (and
    /// index) holding the element, and its component id (statement name, or `stmt.n` for an
    /// inline call). The root's key is its statement id.
    std::string key;
    /// The element; valid while the RenderTree that owns it is alive. To keep anything past the
    /// next render, keep `snapshot` instead.
    const Element* element = nullptr;
    /// Key, element and child keys, owned and shared. A node that did not change since the
    /// previous render keeps the previous render's snapshot (the same pointer).
    std::shared_ptr<const NodeSnapshot> snapshot;
    /// Index of the parent node, or -1 for the root.
    int parent = -1;
    /// Child nodes in prop order (elements directly in a prop or in a list prop).
    std::vector<int> children;
    /// The element or anything below it renders differently from the previous render's node
    /// with the same key (props compared deeply; the streaming `partial` flag ignored).
    bool changed = true;
    /// The element's own props changed (child elements compared by key only): a renderer that
    /// reconciles children separately rebuilds this node only when this is true.
    bool selfChanged = true;
    /// No node with this key was in the previous render.
    bool added = true;
};

struct ASHLAR_API RenderTree {
    /// The evaluated root element, or null when nothing renders.
    Value root;
    /// Every element in pre-order; nodes[0] is the root when there is one.
    std::vector<RenderNode> nodes;
    /// Keys present in the previous render and gone from this one.
    std::vector<std::string> removed;
    /// A query is fetching, or waits for generation to finish.
    bool isQueryLoading = false;
    /// Failed queries: their fallback values must not be shown as current data.
    ErrorList queryErrors;
    /// Increases whenever a render produced a different tree.
    std::uint64_t revision = 0;

    const RenderNode* find(std::string_view key) const;
    const RenderNode* nodeOf(const Element* element) const;

    /// Builds the node index for `root`, comparing with `previous` for the change flags.
    static RenderTree build(Value root, const RenderTree* previous);

private:
    std::unordered_map<std::string, int> byKey_;
    std::unordered_map<const Element*, int> byElement_;
};

/// True when two values render the same: equal data, elements compared on type, statement id,
/// component id and props (`partial` ignored), plans and bindings by content.
ASHLAR_API bool rendersSame(const Value& a, const Value& b);

}  // namespace ashlar
