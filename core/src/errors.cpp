#include <ashlar/errors.h>

namespace ashlar {

Value Error::toJson() const {
    Object o;
    o.set("source", source);
    o.set("code", code);
    o.set("message", message);
    if (statementId) o.set("statementId", *statementId);
    if (component) o.set("component", *component);
    if (path) o.set("path", *path);
    if (toolName) o.set("toolName", *toolName);
    if (hint) o.set("hint", *hint);
    if (warning) o.set("severity", "warning");
    return Value(std::move(o));
}

}  // namespace ashlar
