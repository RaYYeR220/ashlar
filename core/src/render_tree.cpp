#include <ashlar/render_tree.h>

#include <unordered_set>

namespace ashlar {
namespace {

bool rendersSameAt(const Value& a, const Value& b, int depth) {
    if (a.sameRef(b)) return true;
    // Deeper than any program builds: render again.
    if (depth > 64) return false;
    if (a.kind() != b.kind()) return false;
    switch (a.kind()) {
        case Kind::Number: return false;  // Object.is already said no (NaN, +0/-0)
        case Kind::Array: {
            const Array& x = a.asArray();
            const Array& y = b.asArray();
            if (x.size() != y.size()) return false;
            for (std::size_t i = 0; i < x.size(); ++i) {
                if (!rendersSameAt(x[i], y[i], depth + 1)) return false;
            }
            return true;
        }
        case Kind::Object: {
            // Same keys in the same order: components may iterate an object's keys.
            const auto& x = a.asObject().entries();
            const auto& y = b.asObject().entries();
            if (x.size() != y.size()) return false;
            for (std::size_t i = 0; i < x.size(); ++i) {
                if (x[i].first != y[i].first || !rendersSameAt(x[i].second, y[i].second, depth + 1)) return false;
            }
            return true;
        }
        case Kind::Element: {
            const Element& x = a.asElement();
            const Element& y = b.asElement();
            return x.typeName == y.typeName && x.statementId == y.statementId && x.componentId == y.componentId &&
                   rendersSameAt(Value(x.props), Value(y.props), depth + 1);
        }
        default: return a == b;  // plans, bindings, expressions: by content
    }
}

// A prop with its child elements replaced by their keys: what the element itself shows.
bool ownPropsSame(const Element& a, const Element& b) {
    if (a.typeName != b.typeName || a.statementId != b.statementId || a.componentId != b.componentId) return false;
    const auto& x = a.props.entries();
    const auto& y = b.props.entries();
    if (x.size() != y.size()) return false;
    const auto shallow = [](const Value& p, const Value& q) {
        if (p.isElement() && q.isElement()) return p.asElement().componentId == q.asElement().componentId;
        if (p.isArray() && q.isArray()) {
            const Array& pa = p.asArray();
            const Array& qa = q.asArray();
            if (pa.size() != qa.size()) return false;
            for (std::size_t i = 0; i < pa.size(); ++i) {
                if (pa[i].isElement() && qa[i].isElement()) {
                    if (pa[i].asElement().componentId != qa[i].asElement().componentId) return false;
                } else if (!rendersSameAt(pa[i], qa[i], 1)) {
                    return false;
                }
            }
            return true;
        }
        return rendersSameAt(p, q, 1);
    };
    for (std::size_t i = 0; i < x.size(); ++i) {
        if (x[i].first != y[i].first || !shallow(x[i].second, y[i].second)) return false;
    }
    return true;
}

struct Builder {
    RenderTree& tree;
    // The element Value of each node (shares the payload), for its snapshot.
    std::vector<Value>& elements;

    int add(const Value& v, const std::string& key, int parent) {
        const Element& el = v.asElement();
        const int index = static_cast<int>(tree.nodes.size());
        RenderNode node;
        node.key = key;
        node.element = &el;
        node.parent = parent;
        tree.nodes.push_back(std::move(node));
        elements.push_back(v);
        for (const auto& [prop, value] : el.props) visit(value, key + "/" + prop, index);
        return index;
    }

    static std::string idOf(const Element& el) { return el.componentId.empty() ? el.typeName : el.componentId; }

    void visit(const Value& v, const std::string& base, int parent) {
        if (v.isElement()) {
            const int child = add(v, base + ":" + idOf(v.asElement()), parent);
            tree.nodes[static_cast<std::size_t>(parent)].children.push_back(child);
            return;
        }
        if (v.isArray()) {
            const Array& items = v.asArray();
            for (std::size_t i = 0; i < items.size(); ++i) {
                const std::string at = base + "[" + std::to_string(i) + "]";
                if (items[i].isElement()) {
                    const int child = add(items[i], at + ":" + idOf(items[i].asElement()), parent);
                    tree.nodes[static_cast<std::size_t>(parent)].children.push_back(child);
                } else if (items[i].isArray()) {
                    visit(items[i], at, parent);
                }
            }
        }
    }
};

}  // namespace

bool rendersSame(const Value& a, const Value& b) { return rendersSameAt(a, b, 0); }

std::string_view NodeSnapshot::typeName() const noexcept {
    const Element* el = element.asElementPtr();
    return el ? std::string_view(el->typeName) : std::string_view();
}

const Object* NodeSnapshot::props() const noexcept {
    const Element* el = element.asElementPtr();
    return el ? &el->props : nullptr;
}

const Value* NodeSnapshot::prop(std::string_view name) const noexcept {
    const Object* p = props();
    return p ? p->find(name) : nullptr;
}

const RenderNode* RenderTree::find(std::string_view key) const {
    const auto it = byKey_.find(std::string(key));
    return it == byKey_.end() ? nullptr : &nodes[static_cast<std::size_t>(it->second)];
}

const RenderNode* RenderTree::nodeOf(const Element* element) const {
    const auto it = byElement_.find(element);
    return it == byElement_.end() ? nullptr : &nodes[static_cast<std::size_t>(it->second)];
}

RenderTree RenderTree::build(Value root, const RenderTree* previous) {
    RenderTree tree;
    tree.root = std::move(root);
    std::vector<Value> elements;
    if (tree.root.isElement()) {
        Builder b{tree, elements};
        const Element& el = tree.root.asElement();
        b.add(tree.root, el.statementId.empty() ? (el.componentId.empty() ? el.typeName : el.componentId) : el.statementId, -1);
    }
    for (std::size_t i = 0; i < tree.nodes.size(); ++i) {
        RenderNode& n = tree.nodes[i];
        tree.byKey_[n.key] = static_cast<int>(i);
        tree.byElement_[n.element] = static_cast<int>(i);
        const RenderNode* before = previous ? previous->find(n.key) : nullptr;
        if (!before) continue;
        n.added = false;
        n.changed = !(before->element == n.element || rendersSameAt(Value(before->element->props), Value(n.element->props), 1)) ||
                    before->element->typeName != n.element->typeName;
        n.selfChanged = n.changed && !ownPropsSame(*before->element, *n.element);
        if (!n.changed && before->snapshot) n.snapshot = before->snapshot;
    }
    for (std::size_t i = 0; i < tree.nodes.size(); ++i) {
        RenderNode& n = tree.nodes[i];
        if (n.snapshot) continue;
        auto snap = std::make_shared<NodeSnapshot>();
        snap->key = n.key;
        snap->element = elements[i];
        snap->childKeys.reserve(n.children.size());
        for (int c : n.children) snap->childKeys.push_back(tree.nodes[static_cast<std::size_t>(c)].key);
        n.snapshot = std::move(snap);
    }
    if (previous) {
        for (const RenderNode& n : previous->nodes) {
            if (!tree.byKey_.count(n.key)) tree.removed.push_back(n.key);
        }
    }
    return tree;
}

}  // namespace ashlar
