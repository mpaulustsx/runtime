#include "compile_check.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <string>
#include <system_error>

namespace
{
    char fold(char c)
    {
        if (c == '\\') { return '/'; }
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }

    bool match(std::string_view pattern, std::string_view path)
    {
        size_t p = 0;
        size_t s = 0;
        while (p < pattern.size())
        {
            if (pattern[p] == '*')
            {
                if (p + 1 < pattern.size() && pattern[p + 1] == '*')
                {
                    p += 2;
                    while (p < pattern.size() && pattern[p] == '*') { p++; }
                    if (p < pattern.size() && fold(pattern[p]) == '/')
                    {
                        // "**/": zero or more whole directories.
                        auto rest = pattern.substr(p + 1);
                        if (match(rest, path.substr(s))) { return true; }
                        for (size_t t = s; t < path.size(); t++)
                        {
                            if (fold(path[t]) == '/' && match(rest, path.substr(t + 1))) { return true; }
                        }
                        return false;
                    }
                    // "**" elsewhere: anything, including '/'.
                    auto rest = pattern.substr(p);
                    for (size_t t = s; t <= path.size(); t++)
                    {
                        if (match(rest, path.substr(t))) { return true; }
                    }
                    return false;
                }
                // "*": anything within one path component.
                auto rest = pattern.substr(p + 1);
                for (size_t t = s; t <= path.size(); t++)
                {
                    if (match(rest, path.substr(t))) { return true; }
                    if (t < path.size() && fold(path[t]) == '/') { return false; }
                }
                return false;
            }
            if (s >= path.size()) { return false; }
            if (pattern[p] == '?')
            {
                if (fold(path[s]) == '/') { return false; }
            }
            else if (fold(pattern[p]) != fold(path[s]))
            {
                return false;
            }
            p++;
            s++;
        }
        return s == path.size();
    }

    // UTF-8 generic (forward slash) form; unlike generic_string() this
    // cannot fail on Windows for names outside the active code page.
    std::string generic_utf8(const std::filesystem::path& path)
    {
        auto text = path.generic_u8string();
        return std::string(text.begin(), text.end());
    }

    bool has_sqf_extension(const std::filesystem::path& path)
    {
        auto extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        return extension == ".sqf";
    }
}

bool sqf::cli::glob_match(std::string_view pattern, std::string_view path)
{
    return match(pattern, path);
}

sqf::cli::compile_check_inputs sqf::cli::collect_compile_check_files(
    const std::vector<std::string>& inputs,
    const std::vector<std::string>& excludes)
{
    compile_check_inputs result;
    std::set<std::filesystem::path> seen;
    auto add = [&](const std::filesystem::path& file) {
        if (seen.insert(file).second)
        {
            result.files.push_back({ file, false });
        }
    };

    for (auto& input : inputs)
    {
        std::error_code ec;
        auto root = std::filesystem::absolute(std::filesystem::path(input), ec).lexically_normal();
        if (ec)
        {
            result.files.push_back({ std::filesystem::path(input), true });
            continue;
        }
        if (std::filesystem::is_directory(root, ec))
        {
            std::vector<std::filesystem::path> found;
            std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec);
            for (; !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
            {
                std::error_code entry_ec;
                if (!it->is_regular_file(entry_ec) || !has_sqf_extension(it->path()))
                {
                    continue;
                }
                auto relative = generic_utf8(it->path().lexically_relative(root));
                bool excluded = std::any_of(excludes.begin(), excludes.end(),
                    [&relative](const std::string& pattern) { return glob_match(pattern, relative); });
                if (excluded)
                {
                    result.excluded++;
                    continue;
                }
                found.push_back(it->path().lexically_normal());
            }
            std::sort(found.begin(), found.end(), [](const std::filesystem::path& l, const std::filesystem::path& r) {
                return generic_utf8(l) < generic_utf8(r);
            });
            for (auto& file : found)
            {
                add(file);
            }
        }
        else if (std::filesystem::is_regular_file(root, ec))
        {
            add(root);
        }
        else
        {
            result.files.push_back({ std::filesystem::path(input), true });
        }
    }
    return result;
}
