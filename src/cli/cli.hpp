#pragma once
#include "../runtime/logging.h"
#include "../runtime/runtime.h"
#include "run_report.hpp"

#include <filesystem>
#include <vector>
#include <string>
#include <unordered_map>
#include <functional>
#include <utility>
#include <optional>

namespace TCLAP
{
    class CmdLine;
}

class cli
{
    sqf::cli::report_logger m_logger;
    sqf::runtime::runtime m_runtime;
    bool m_cli_file;
    bool m_parse_only;
    bool m_good;
    bool m_automated;
    // Run evaluation (--fail-on-error, --report-json, ...). Applied once,
    // by the outermost run() - a --cli-file run re-enters run().
    size_t m_run_depth;
    bool m_fail_on_error;
    bool m_report_unimplemented;
    std::string m_report_json;
    std::optional<sqf::cli::compile_check_summary> m_compile_check;
    std::unordered_map<std::string, std::vector<std::function<std::pair<std::filesystem::path, std::string>()>>> m_files;
    // physical -> virtual, as given to -v. Kept around so a top-level
    // -i/--input-sqf file can be told which virtual directory it lives in,
    // the same way a file reached through #include already is - without it,
    // the entry file's own "..\..." includes have nothing to resolve
    // against and always fail.
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> m_virtual_mappings;
    std::string virtual_path_for(const std::filesystem::path& physical) const;
    // Virtual path of the file itself (not its directory), the form a file
    // loaded through preprocessFileLineNumbers carries at runtime.
    std::string virtual_file_path_for(const std::filesystem::path& physical) const;

    void handle_files();
    void mount_filesystem(const std::vector<std::string>& mappings);
    int cli_from_file(const char* arg0, std::filesystem::path path);
    int run_impl(size_t argc, const char** argv);
    void compile_check(const std::vector<std::string>& inputs, const std::vector<std::string>& excludes);
    sqf::cli::compile_check_result compile_check_file(const std::filesystem::path& path);
    int finalize(int exit_code);
public:
    cli();
    int run(size_t argc, const char** argv);

    static std::string version_string();

    bool verbose() const { return m_logger.isEnabled(loglevel::verbose); }
};