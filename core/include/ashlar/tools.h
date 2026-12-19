#pragma once

// Tools behind Query() and Mutation() (language.md, section 6.4). The host supplies them; a
// call completes through a callback, on the host's thread, now or later.

#include <ashlar/export.h>
#include <ashlar/value.h>

#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ashlar {

struct ASHLAR_API ToolResult {
    enum class Status : unsigned char { Ok, NotFound, Error, McpError };
    Status status = Status::Ok;
    Value data;
    /// Error text: the tool's failure, or an MCP tool error.
    std::string message;
    /// NotFound: the tools there are, for the hint.
    std::vector<std::string> availableTools;

    static ToolResult ok(Value v) { return {Status::Ok, std::move(v), {}, {}}; }
    static ToolResult error(std::string m) { return {Status::Error, Value(), std::move(m), {}}; }
};

using ToolCompletion = std::function<void(ToolResult)>;

class ASHLAR_API ToolProvider {
public:
    virtual ~ToolProvider() = default;
    /// Runs `tool` with `args`. Tool names are case-sensitive. `done` must be called exactly
    /// once, on the host's thread; it may be called before `callTool` returns.
    virtual void callTool(const std::string& tool, const Value& args, ToolCompletion done) = 0;
};

/// A map of named tools. An unknown name completes with NotFound and the list of names.
class ASHLAR_API ToolMap final : public ToolProvider {
public:
    using Handler = std::function<void(const Value& args, ToolCompletion done)>;

    void set(std::string name, Handler handler);
    /// A tool that answers at once.
    void setSync(std::string name, std::function<ToolResult(const Value& args)> fn);
    void remove(std::string_view name);
    bool has(std::string_view name) const;

    void callTool(const std::string& tool, const Value& args, ToolCompletion done) override;

private:
    std::map<std::string, Handler, std::less<>> handlers_;
};

}  // namespace ashlar
