#pragma once

#include <regex>
#include <string>

namespace ggg {
namespace utils {

/// Quote @p text as a JSON string, escaping quotes, backslashes and control characters.
inline std::string json_string(const std::string &text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            const char *hex = "0123456789abcdef";
            out += "\\u00";
            out += hex[(c >> 4) & 0xf];
            out += hex[c & 0xf];
        } else {
            out += c;
        }
    }
    return out + '"';
}

/// @p text as a JSON value: unquoted if it is a JSON number (e.g. `12`, `-0.5`, `1e-3`), otherwise a JSON string.
inline std::string json_value(const std::string &text) {
    static const std::regex number(R"(-?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?)"); // RFC 8259 number
    return std::regex_match(text, number) ? text : json_string(text);
}

} // namespace utils
} // namespace ggg
