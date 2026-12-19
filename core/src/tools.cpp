#include <ashlar/tools.h>

namespace ashlar {

void ToolMap::set(std::string name, Handler handler) { handlers_[std::move(name)] = std::move(handler); }

void ToolMap::setSync(std::string name, std::function<ToolResult(const Value& args)> fn) {
    handlers_[std::move(name)] = [fn = std::move(fn)](const Value& args, ToolCompletion done) { done(fn(args)); };
}

void ToolMap::remove(std::string_view name) {
    const auto it = handlers_.find(name);
    if (it != handlers_.end()) handlers_.erase(it);
}

bool ToolMap::has(std::string_view name) const { return handlers_.find(name) != handlers_.end(); }

void ToolMap::callTool(const std::string& tool, const Value& args, ToolCompletion done) {
    const auto it = handlers_.find(tool);
    if (it == handlers_.end()) {
        ToolResult r;
        r.status = ToolResult::Status::NotFound;
        std::string available;
        for (const auto& entry : handlers_) {
            r.availableTools.push_back(entry.first);
            available += (available.empty() ? "" : ", ") + entry.first;
        }
        r.message = "[openui] No handler for tool \"" + tool + "\". Available: " + (available.empty() ? "(none)" : available);
        done(std::move(r));
        return;
    }
    // Copy: the handler may replace itself in the map while running.
    const Handler handler = it->second;
    handler(args, std::move(done));
}

}  // namespace ashlar
