#include <ashlar/store.h>

namespace ashlar {
namespace {

// Two plain objects with the same keys holding the same references (form data).
bool shallowSame(const Value& a, const Value& b) {
    if (!a.isObject() || !b.isObject()) return false;
    const Object& x = a.asObject();
    const Object& y = b.asObject();
    if (x.size() != y.size()) return false;
    for (const auto& [key, value] : x) {
        const Value* other = y.find(key);
        if (!other || !value.sameRef(*other)) return false;
    }
    return true;
}

}  // namespace

void Store::set(const std::string& name, Value value, bool pristine) {
    if (pristine) pristine_.insert(name);
    else pristine_.erase(name);
    if (const Value* existing = state_.find(name)) {
        if (existing->sameRef(value) || shallowSame(value, *existing)) return;
    }
    state_.set(name, std::move(value));
    ++version_;
    notify();
}

void Store::initialize(const Object& defaults, const Object& persisted) {
    bool changed = false;
    for (const auto& [key, value] : persisted) {
        pristine_.erase(key);
        const Value* existing = state_.find(key);
        if (!existing || !existing->sameRef(value)) {
            state_.set(key, value);
            changed = true;
        }
    }
    for (const auto& [key, value] : defaults) {
        const Value* existing = state_.find(key);
        if (!existing) {
            state_.set(key, value);
            pristine_.insert(key);
            changed = true;
        } else if (pristine_.count(key) && !existing->sameRef(value)) {
            // A default read from a truncated statement is replaced by the full one.
            state_.set(key, value);
            changed = true;
        }
    }
    if (changed) {
        ++version_;
        notify();
    }
}

SubscriptionId Store::subscribe(std::function<void()> listener) {
    const SubscriptionId id = nextId_++;
    listeners_.emplace_back(id, std::move(listener));
    return id;
}

void Store::unsubscribe(SubscriptionId id) {
    for (auto it = listeners_.begin(); it != listeners_.end(); ++it) {
        if (it->first == id) {
            listeners_.erase(it);
            return;
        }
    }
}

void Store::notify() {
    // Listeners may subscribe or unsubscribe while being called.
    const auto current = listeners_;
    for (const auto& entry : current) entry.second();
}

void Store::clear() {
    state_ = Object();
    pristine_.clear();
    listeners_.clear();
    ++version_;
}

}  // namespace ashlar
