#pragma once

// The built-in calls of language.md, sections 3.4 and 6.3, as a constant table.

#include <array>
#include <cstddef>
#include <string_view>

namespace ashlar::detail {

enum class BuiltinKind : unsigned char { Function, Step };

struct BuiltinInfo {
    std::string_view name;
    BuiltinKind kind;
    bool lazy;
    std::size_t paramCount;
    std::array<std::string_view, 4> params;
};

inline constexpr std::array<BuiltinInfo, 20> kBuiltins = {{
    {"Count", BuiltinKind::Function, false, 1, {"array"}},
    {"First", BuiltinKind::Function, false, 1, {"array"}},
    {"Last", BuiltinKind::Function, false, 1, {"array"}},
    {"Sum", BuiltinKind::Function, false, 1, {"numbers"}},
    {"Avg", BuiltinKind::Function, false, 1, {"numbers"}},
    {"Min", BuiltinKind::Function, false, 1, {"numbers"}},
    {"Max", BuiltinKind::Function, false, 1, {"numbers"}},
    {"Sort", BuiltinKind::Function, false, 3, {"array", "field", "direction"}},
    {"Filter", BuiltinKind::Function, false, 4, {"array", "field", "operator", "value"}},
    {"Round", BuiltinKind::Function, false, 2, {"number", "decimals"}},
    {"Abs", BuiltinKind::Function, false, 1, {"number"}},
    {"Floor", BuiltinKind::Function, false, 1, {"number"}},
    {"Ceil", BuiltinKind::Function, false, 1, {"number"}},
    {"Each", BuiltinKind::Function, true, 3, {"array", "varName", "template"}},
    {"Run", BuiltinKind::Step, true, 1, {"ref"}},
    {"ToAssistant", BuiltinKind::Step, false, 2, {"message", "context"}},
    {"OpenUrl", BuiltinKind::Step, false, 1, {"url"}},
    {"Set", BuiltinKind::Step, true, 2, {"variable", "value"}},
    {"Reset", BuiltinKind::Step, true, 1, {"variable"}},
    {"Action", BuiltinKind::Step, true, 1, {"steps"}},
}};

constexpr const BuiltinInfo* findBuiltin(std::string_view name) noexcept {
    for (const BuiltinInfo& b : kBuiltins) {
        if (b.name == name) return &b;
    }
    return nullptr;
}

/// True for a built-in step or `Action` (the TypeScript `isStep` without library actions).
constexpr bool isBuiltinStep(std::string_view name) noexcept {
    const BuiltinInfo* b = findBuiltin(name);
    return b && b->kind == BuiltinKind::Step;
}

}  // namespace ashlar::detail
