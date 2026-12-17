#pragma once
// One value of Atmosphère's system_settings.ini, read and changed as text: the
// owner's other lines and comments stay as they are.

#include <cctype>
#include <string>

namespace atmosphere_ini {

inline constexpr const char* kPath = "sdmc:/atmosphere/config/system_settings.ini";

namespace detail {
inline std::string trimmed(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

struct Place {
    std::size_t begin = std::string::npos, end = 0; // the line of the key, without its line ending
    std::size_t sectionEnd = std::string::npos;     // after the last line with text of the section
    std::string value;
};

// The last one wins, as when Atmosphère reads the file.
inline Place find(const std::string& text, const std::string& section, const std::string& key) {
    Place out;
    bool inside = false;
    for (std::size_t at = 0; at < text.size();) {
        std::size_t nl = text.find('\n', at);
        const std::size_t next = nl == std::string::npos ? text.size() : nl + 1;
        std::size_t end = nl == std::string::npos ? text.size() : nl;
        if (end > at && text[end - 1] == '\r') --end;
        const std::string line = trimmed(text.substr(at, end - at));
        if (!line.empty() && line.front() == '[') {
            const std::size_t close = line.find(']');
            inside = close != std::string::npos && trimmed(line.substr(1, close - 1)) == section;
        }
        if (inside && !line.empty()) {
            out.sectionEnd = next;
            const std::size_t eq = line.find('=');
            if (line.front() != ';' && line.front() != '#' && eq != std::string::npos && trimmed(line.substr(0, eq)) == key) {
                out.begin = at;
                out.end = end;
                out.value = trimmed(line.substr(eq + 1));
                if (const std::size_t note = out.value.find(';'); note != std::string::npos)
                    out.value = trimmed(out.value.substr(0, note));
            }
        }
        at = next;
    }
    return out;
}
} // namespace detail

/// "u8!0x1", or empty when the file does not say.
inline std::string value(const std::string& text, const std::string& section, const std::string& key) {
    return detail::find(text, section, key).value;
}

inline std::string withValue(std::string text, const std::string& section, const std::string& key,
                             const std::string& newValue) {
    const std::string nl = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    const std::string line = key + " = " + newValue;
    const auto at = detail::find(text, section, key);
    if (at.begin != std::string::npos)
        return text.replace(at.begin, at.end - at.begin, line);
    if (at.sectionEnd != std::string::npos) {
        const bool ended = at.sectionEnd > 0 && text[at.sectionEnd - 1] == '\n';
        return text.insert(at.sectionEnd, (ended ? "" : nl) + line + nl);
    }
    if (!text.empty() && text.back() != '\n')
        text += nl;
    return text + "[" + section + "]" + nl + line + nl;
}

} // namespace atmosphere_ini
