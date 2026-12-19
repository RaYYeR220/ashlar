#pragma once

// The stored-message protocol (prompt.md, section 7): `]]>openui:` marker lines around a
// response - `content`, `context`, `end`.

#include <ashlar/export.h>
#include <ashlar/value.h>

#include <string>
#include <string_view>

namespace ashlar {

struct ASHLAR_API ParsedMessage {
    /// Body of the last `content` section, or the whole text when there is none.
    std::string content;
    /// Body of the `context` section: parsed JSON, else the raw text; null when absent.
    Value context;
    /// The winning `content` marker's attributes (`?library=x&...`), as strings.
    Object attributes;
    /// An `end` line follows the winning `content` section.
    bool end = false;
};

/// Splits a stored message. While streaming, a last line that may still become a marker is
/// held back.
ASHLAR_API ParsedMessage parseMessage(std::string_view raw, bool streaming = false);

/// A response as the renderer reads it: the program, and whether a framed response is complete.
struct ASHLAR_API ResponseBundle {
    std::string program;
    /// The text has protocol framing (a content line or an end line).
    bool framed = false;
    /// Not framed, or framed and finished (an end line, or the stream is over).
    bool complete = true;
};

ASHLAR_API ResponseBundle parseResponse(std::string_view response, bool streaming);

}  // namespace ashlar
