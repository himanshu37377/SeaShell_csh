#include "expand.h"
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <glob.h>
#include <pwd.h>
#include <unistd.h>

// ---------------------------------------------------------------------------
// Variable expansion
// ---------------------------------------------------------------------------

std::string expandVariables(const std::string& s, const ShellState& st) {
    std::string result;
    result.reserve(s.size());
    size_t i = 0;

    while (i < s.size()) {
        if (s[i] != '$') {
            result += s[i++];
            continue;
        }
        ++i; // skip '$'
        if (i >= s.size()) {
            result += '$';
            break;
        }

        if (s[i] == '?') {
            result += std::to_string(st.last_exit);
            ++i;
        } else if (s[i] == '$') {
            result += std::to_string(st.shell_pid);
            ++i;
        } else if (s[i] == '!') {
            if (st.last_bg_pid >= 0)
                result += std::to_string(st.last_bg_pid);
            ++i;
        } else if (s[i] == '{') {
            ++i; // skip '{'
            size_t start = i;
            while (i < s.size() && s[i] != '}') ++i;
            std::string varname = s.substr(start, i - start);
            if (i < s.size()) ++i; // skip '}'
            const char* val = getenv(varname.c_str());
            if (val) result += val;
        } else if (std::isalpha(static_cast<unsigned char>(s[i])) || s[i] == '_') {
            size_t start = i;
            while (i < s.size() &&
                   (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_'))
                ++i;
            std::string varname = s.substr(start, i - start);
            const char* val = getenv(varname.c_str());
            if (val) result += val;
        } else {
            // Not a variable — literal '$'
            result += '$';
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// Tilde expansion  (~  or  ~username)
// ---------------------------------------------------------------------------

std::string expandTilde(const std::string& path) {
    if (path.empty() || path[0] != '~') return path;

    // Plain ~ or ~/...
    if (path.size() == 1 || path[1] == '/') {
        const char* home = getenv("HOME");
        if (!home) {
            struct passwd* pw = getpwuid(getuid());
            home = pw ? pw->pw_dir : "";
        }
        return std::string(home) + path.substr(1);
    }

    // ~username form
    size_t slash = path.find('/');
    std::string username =
        path.substr(1, slash == std::string::npos ? std::string::npos : slash - 1);
    struct passwd* pw = getpwnam(username.c_str());
    if (!pw) return path; // unknown user — leave it as-is

    std::string rest = (slash == std::string::npos) ? "" : path.substr(slash);
    return std::string(pw->pw_dir) + rest;
}

// ---------------------------------------------------------------------------
// Full word-list expansion: variables → tilde → glob
// ---------------------------------------------------------------------------

std::vector<std::string> expandWords(const std::vector<std::string>& words,
                                     const ShellState& st) {
    std::vector<std::string> result;
    result.reserve(words.size());

    for (const auto& word : words) {
        // 1. Variable substitution
        std::string expanded = expandVariables(word, st);

        // 2. Tilde expansion (only at start of a word)
        if (!expanded.empty() && expanded[0] == '~') {
            expanded = expandTilde(expanded);
        }

        // 3. Glob expansion — only if the word contains metacharacters
        bool has_glob = (expanded.find('*') != std::string::npos ||
                         expanded.find('?') != std::string::npos ||
                         expanded.find('[') != std::string::npos);

        if (has_glob) {
            glob_t g;
            int flags = GLOB_TILDE | GLOB_NOCHECK; // NOCHECK: keep pattern if no match
            if (glob(expanded.c_str(), flags, nullptr, &g) == 0) {
                for (size_t k = 0; k < g.gl_pathc; ++k) {
                    result.emplace_back(g.gl_pathv[k]);
                }
                globfree(&g);
            } else {
                globfree(&g);
                result.push_back(expanded); // no match — keep original
            }
        } else {
            result.push_back(std::move(expanded));
        }
    }

    return result;
}
