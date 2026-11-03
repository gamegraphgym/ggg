#pragma once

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
    std::size_t i = 0;
    const auto digits = [&] {
        const std::size_t start = i;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9') {
            ++i;
        }
        return i > start;
    };
    if (i < text.size() && text[i] == '-') {
        ++i;
    }
    bool number = i < text.size() && text[i] == '0' ? (++i, true) : digits();
    if (number && i < text.size() && text[i] == '.') {
        ++i;
        number = digits();
    }
    if (number && i < text.size() && (text[i] == 'e' || text[i] == 'E')) {
        ++i;
        if (i < text.size() && (text[i] == '+' || text[i] == '-')) {
            ++i;
        }
        number = digits();
    }
    return number && i == text.size() ? text : json_string(text);
}

} // namespace utils
} // namespace ggg
