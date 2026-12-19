#pragma once

// The state store (language.md, section 5.1): a flat map from `$name` (and form names) to
// values, scoped to one rendered program.

#include <ashlar/export.h>
#include <ashlar/value.h>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ashlar {

using SubscriptionId = std::uint64_t;

class ASHLAR_API Store {
public:
    /// The value, or nullptr when the key was never set.
    const Value* get(std::string_view name) const { return state_.find(name); }

    /// Writes a value and notifies listeners when it changed (same reference, or a plain object
    /// with the same members, is no change). `pristine` marks a declared default that a later
    /// parse may still replace.
    void set(const std::string& name, Value value, bool pristine = false);

    /// Applies declared defaults and persisted state. Persisted values win; a default only fills
    /// a key with no value or one still holding its previous default. Keys are never deleted.
    void initialize(const Object& defaults, const Object& persisted);

    SubscriptionId subscribe(std::function<void()> listener);
    void unsubscribe(SubscriptionId id);

    /// Every key and value, in first-write order.
    const Object& snapshot() const noexcept { return state_; }
    /// Changes on every write that changed something.
    std::uint64_t version() const noexcept { return version_; }

    void clear();

private:
    void notify();

    Object state_;
    std::unordered_set<std::string> pristine_;
    std::vector<std::pair<SubscriptionId, std::function<void()>>> listeners_;
    SubscriptionId nextId_ = 1;
    std::uint64_t version_ = 0;
};

}  // namespace ashlar
