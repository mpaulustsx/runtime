#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// File discovery for --compile-check / --compile-check-exclude.
namespace sqf::cli
{
    // Matches a path (forward slashes) against a glob pattern:
    //   *   any run of characters except '/'
    //   **  any run of characters including '/'; "**/" also matches no
    //       directory at all, so "**/x.sqf" matches "x.sqf" and "a/b/x.sqf"
    //   ?   exactly one character except '/'
    // Backslashes in the pattern are treated as '/'. Matching ignores ASCII
    // case, like Arma (and Windows/macOS) file name lookup does.
    bool glob_match(std::string_view pattern, std::string_view path);

    struct compile_check_file
    {
        // Absolute and normalized; the input as given if missing.
        std::filesystem::path path;
        // The input is neither a regular file nor a directory.
        bool missing = false;
    };

    struct compile_check_inputs
    {
        // De-duplicated, in command line order; the files found in one
        // directory input are sorted by path.
        std::vector<compile_check_file> files;
        // Files skipped because they matched an exclude pattern.
        size_t excluded = 0;
    };

    // A directory input is searched recursively for files with the
    // extension ".sqf" (compared case-insensitively); the exclude patterns
    // are matched against the path relative to that directory. A file input
    // is always checked, whatever its extension.
    compile_check_inputs collect_compile_check_files(
        const std::vector<std::string>& inputs,
        const std::vector<std::string>& excludes);
}
