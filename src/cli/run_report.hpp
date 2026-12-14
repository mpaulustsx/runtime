#pragma once
#include "../runtime/logging.h"

#include <array>
#include <cstddef>
#include <map>
#include <mutex>
#include <ostream>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Machine-readable evaluation of a CLI run, so CI pipelines do not have to
// scrape colored console output: a logger that records what was logged, plus
// the writers for the JSON report (--report-json) and the unimplemented
// command summary (--report-unimplemented).
namespace sqf::cli
{
    // Codes for messages the CLI itself logs. They live outside every range
    // used in logging.h (10000-70999) so they cannot clash with runtime codes.
    namespace codes
    {
        // warning: a --suppress-warning value named an error/fatal code.
        constexpr size_t suppress_ignored = 90001;
        // error: a --compile-check input does not exist or cannot be read.
        constexpr size_t input_error = 90002;
        // error: the run was aborted by an exception (eg. missing input file).
        constexpr size_t unhandled_exception = 90003;
    }

    // Returns true if the given code belongs to a message of level error or
    // fatal in logging.h. Used to refuse --suppress-warning for such codes up
    // front; report_logger additionally never suppresses an error/fatal
    // message, so a code missing here can never hide an error.
    bool is_error_code(size_t code);

    // A message raised by the CLI itself (not by the runtime).
    class cli_message : public logmessage::RuntimeLogMessageBase
    {
        std::string m_text;
    public:
        cli_message(loglevel level, size_t code, LogLocationInfo location, std::string text) :
            RuntimeLogMessageBase(level, code, std::move(location)), m_text(std::move(text)) {}

        [[nodiscard]] std::string formatMessage() const override;
    };

    // One logged message, as listed in the JSON report.
    struct report_entry
    {
        loglevel level = loglevel::error;
        size_t code = 0;
        std::string file;
        size_t line = 0;
        size_t column = 0;
        // formatMessage() without the location prefix, the level prefix and
        // ANSI escape sequences.
        std::string message;
    };

    // Calls to a stub command (logged as WarningMessage "NOT IMPLEMENTED").
    struct unimplemented_entry
    {
        std::string command;
        size_t count = 0;
        // Location of the first call.
        std::string file;
        size_t line = 0;
        size_t column = 0;
    };

    struct compile_check_result
    {
        std::string file;
        bool ok = true;
        std::vector<report_entry> errors;
        bool errors_truncated = false;
    };

    struct compile_check_summary
    {
        std::vector<compile_check_result> results;
        size_t excluded = 0;

        [[nodiscard]] size_t failed() const;
    };

    // Prints messages exactly like StdOutLogger and records them for the
    // report. Thread-safe, as the interactive mode logs from a VM thread.
    class report_logger : public Logger
    {
    public:
        static constexpr size_t max_listed_entries = 2000;

    private:
        mutable std::mutex m_mutex;
        std::set<size_t> m_suppressed;
        bool m_unimplemented_as_error = false;

        std::array<size_t, 6> m_counts{};
        std::vector<report_entry> m_errors;
        std::vector<report_entry> m_warnings;
        bool m_errors_truncated = false;
        bool m_warnings_truncated = false;
        std::map<std::string, unimplemented_entry> m_unimplemented;

        bool m_capturing = false;
        std::vector<report_entry> m_captured;
        bool m_captured_truncated = false;

        void process(const LogMessageBase& message, bool print);

    public:
        report_logger() : Logger() {}

        void log(const LogMessageBase& message) override { process(message, true); }
        // Records the message for the report without printing it.
        void record(const LogMessageBase& message) { process(message, false); }

        // Drops messages of level warning/info/verbose/trace with this code
        // from output, counts and the report.
        void suppress(size_t code);
        // Counts stub command calls as errors instead of warnings.
        void unimplemented_as_error(bool flag);

        [[nodiscard]] size_t count(loglevel level) const;
        // True if any message of level error or fatal was recorded.
        [[nodiscard]] bool has_errors() const;
        [[nodiscard]] std::vector<report_entry> errors(bool& truncated) const;
        [[nodiscard]] std::vector<report_entry> warnings(bool& truncated) const;
        // Sorted by count descending, then command name.
        [[nodiscard]] std::vector<unimplemented_entry> unimplemented() const;

        // Collects every error/fatal message logged until end_capture().
        void begin_capture();
        std::vector<report_entry> end_capture(bool& truncated);
    };

    // JSON string literal (including the quotes). Escapes quotes,
    // backslashes and control characters, passes valid UTF-8 through and
    // replaces invalid UTF-8 bytes with U+FFFD so the file always decodes.
    std::string json_quote(std::string_view text);

    // Removes ANSI escape sequences (eg. color codes).
    std::string strip_ansi(std::string_view text);

    // Exit code as seen by the parent process (0-255 on POSIX).
    long long observed_exit_code(int exit_code);

    // "Unimplemented commands called: N distinct, M calls" + one line each.
    void write_unimplemented_summary(std::ostream& out, const report_logger& logger);

    // Writes the --report-json file. compile_check may be null.
    // Returns false (and fills error) if the file could not be written.
    bool write_json_report(
        const std::string& path,
        std::string_view version,
        int exit_code,
        const report_logger& logger,
        const compile_check_summary* compile_check,
        std::string& error);
}
