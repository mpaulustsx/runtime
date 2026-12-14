#include "run_report.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>

namespace
{
    // Every error/fatal errorCode declared in src/runtime/logging.h, sorted.
    // Keep in sync when adding messages there (tests/cli/check_cli.py
    // --check-error-codes verifies this table against logging.h).
    constexpr size_t error_codes[] = {
        10001, 10003, 10004, 10009, 10010, 10011, 10012,
        20001, 20002, 20003, 20004, 20005, 20006, 20007, 20008, 20009, 20010,
        20011, 20012, 20013, 20014, 20015, 20016, 20017, 20018, 20019, 20020,
        20021,
        30001, 30002, 30003, 30004, 30005, 30006, 30007, 30008, 30009, 30010,
        30011, 30012, 30015,
        40001, 40002, 40003, 40004, 40005, 40006, 40007, 40008, 40009, 40010,
        40011, 40012, 40013,
        60001, 60002, 60003, 60005, 60007, 60009, 60011, 60016, 60018, 60020,
        60021, 60023, 60024, 60026, 60037, 60041, 60043, 60046, 60047, 60049,
        60058, 60060, 60062, 60064, 60068, 60071, 60072, 60074, 60076, 60077,
        60078, 60079, 60081, 60087, 60092, 60096, 60098,
        70014, 70016, 70017, 70019, 70020,
    };

    const char* level_name(loglevel level)
    {
        switch (level)
        {
            case loglevel::fatal: return "fatal";
            case loglevel::error: return "error";
            case loglevel::warning: return "warning";
            case loglevel::info: return "info";
            case loglevel::verbose: return "verbose";
            case loglevel::trace: return "trace";
            default: return "unknown";
        }
    }

    std::string trim_trailing_whitespace(std::string text)
    {
        auto end = text.find_last_not_of(" \t\r\n");
        text.erase(end == std::string::npos ? 0 : end + 1);
        return text;
    }

    void write_entry(std::ostream& out, const sqf::cli::report_entry& entry)
    {
        out << "{\"level\": " << sqf::cli::json_quote(level_name(entry.level))
            << ", \"code\": " << entry.code
            << ", \"file\": " << sqf::cli::json_quote(entry.file)
            << ", \"line\": " << entry.line
            << ", \"column\": " << entry.column
            << ", \"message\": " << sqf::cli::json_quote(entry.message)
            << "}";
    }

    void write_entries(std::ostream& out, const std::vector<sqf::cli::report_entry>& entries, const char* indent)
    {
        if (entries.empty())
        {
            out << "[]";
            return;
        }
        out << "[\n";
        for (size_t i = 0; i < entries.size(); i++)
        {
            out << indent << "  ";
            write_entry(out, entries[i]);
            out << (i + 1 < entries.size() ? ",\n" : "\n");
        }
        out << indent << "]";
    }
}

bool sqf::cli::is_error_code(size_t code)
{
    return std::binary_search(std::begin(error_codes), std::end(error_codes), code);
}

std::string sqf::cli::cli_message::formatMessage() const
{
    if (m_location.path.empty())
    {
        return m_text;
    }
    return m_location.format() + m_text;
}

size_t sqf::cli::compile_check_summary::failed() const
{
    return static_cast<size_t>(std::count_if(results.begin(), results.end(),
        [](const compile_check_result& result) { return !result.ok; }));
}

void sqf::cli::report_logger::process(const LogMessageBase& message, bool print)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto level = message.getLevel();
    const auto code = message.getErrorCode();

    const auto* warning = dynamic_cast<const logmessage::runtime::WarningMessage*>(&message);
    const bool unimplemented = warning != nullptr && warning->source() == "NOT IMPLEMENTED";
    if (unimplemented && m_unimplemented_as_error && level > loglevel::error)
    {
        level = loglevel::error;
    }

    // Only warning/info/verbose/trace may be suppressed; errors never are.
    if (level >= loglevel::warning && m_suppressed.find(code) != m_suppressed.end())
    {
        return;
    }

    auto formatted = message.formatMessage();
    if (print)
    {
        std::cout << Logger::loglevelstring(level) << ' ' << formatted << std::endl;
    }

    m_counts[static_cast<size_t>(level)]++;

    LogLocationInfo location;
    if (const auto* runtime_message = dynamic_cast<const logmessage::RuntimeLogMessageBase*>(&message))
    {
        location = runtime_message->location();
    }

    if (unimplemented)
    {
        auto& entry = m_unimplemented[warning->message()];
        if (entry.count == 0)
        {
            entry.command = warning->message();
            entry.file = location.path;
            entry.line = location.line;
            entry.column = location.col;
        }
        entry.count++;
    }

    if (level > loglevel::warning)
    {
        return;
    }

    // The location is reported in its own fields; drop the "[L1|C2|path]\t"
    // prefix every runtime message starts with.
    auto prefix = location.format();
    if (formatted.compare(0, prefix.length(), prefix) == 0)
    {
        formatted.erase(0, prefix.length());
    }
    report_entry entry{ level, code, location.path, location.line, location.col,
        trim_trailing_whitespace(strip_ansi(formatted)) };

    if (level <= loglevel::error)
    {
        if (m_capturing)
        {
            if (m_captured.size() < max_listed_entries) { m_captured.push_back(entry); }
            else { m_captured_truncated = true; }
        }
        if (m_errors.size() < max_listed_entries) { m_errors.push_back(std::move(entry)); }
        else { m_errors_truncated = true; }
    }
    else
    {
        if (m_warnings.size() < max_listed_entries) { m_warnings.push_back(std::move(entry)); }
        else { m_warnings_truncated = true; }
    }
}

void sqf::cli::report_logger::suppress(size_t code)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_suppressed.insert(code);
}

void sqf::cli::report_logger::unimplemented_as_error(bool flag)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_unimplemented_as_error = flag;
}

size_t sqf::cli::report_logger::count(loglevel level) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_counts[static_cast<size_t>(level)];
}

bool sqf::cli::report_logger::has_errors() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_counts[static_cast<size_t>(loglevel::fatal)] + m_counts[static_cast<size_t>(loglevel::error)] > 0;
}

std::vector<sqf::cli::report_entry> sqf::cli::report_logger::errors(bool& truncated) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    truncated = m_errors_truncated;
    return m_errors;
}

std::vector<sqf::cli::report_entry> sqf::cli::report_logger::warnings(bool& truncated) const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    truncated = m_warnings_truncated;
    return m_warnings;
}

std::vector<sqf::cli::unimplemented_entry> sqf::cli::report_logger::unimplemented() const
{
    std::vector<unimplemented_entry> result;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        result.reserve(m_unimplemented.size());
        for (auto& [name, entry] : m_unimplemented)
        {
            result.push_back(entry);
        }
    }
    std::stable_sort(result.begin(), result.end(), [](const unimplemented_entry& l, const unimplemented_entry& r) {
        if (l.count != r.count) { return l.count > r.count; }
        return l.command < r.command;
    });
    return result;
}

void sqf::cli::report_logger::begin_capture()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_capturing = true;
    m_captured.clear();
    m_captured_truncated = false;
}

std::vector<sqf::cli::report_entry> sqf::cli::report_logger::end_capture(bool& truncated)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_capturing = false;
    truncated = m_captured_truncated;
    m_captured_truncated = false;
    return std::move(m_captured);
}

std::string sqf::cli::json_quote(std::string_view text)
{
    static const char hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(text.size() + 2);
    out.push_back('"');
    size_t i = 0;
    while (i < text.size())
    {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c < 0x80)
        {
            switch (c)
            {
                case '"': out.append("\\\""); break;
                case '\\': out.append("\\\\"); break;
                case '\b': out.append("\\b"); break;
                case '\f': out.append("\\f"); break;
                case '\n': out.append("\\n"); break;
                case '\r': out.append("\\r"); break;
                case '\t': out.append("\\t"); break;
                default:
                    if (c < 0x20 || c == 0x7F)
                    {
                        out.append("\\u00");
                        out.push_back(hex[c >> 4]);
                        out.push_back(hex[c & 0x0F]);
                    }
                    else
                    {
                        out.push_back(static_cast<char>(c));
                    }
                    break;
            }
            i++;
            continue;
        }

        // Multi-byte UTF-8 sequence: pass it through only if it is valid
        // (no truncated/overlong sequences, surrogates or code points past
        // U+10FFFF), otherwise replace the offending byte.
        size_t length = 0;
        uint32_t codepoint = 0;
        if ((c & 0xE0) == 0xC0) { length = 2; codepoint = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { length = 3; codepoint = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { length = 4; codepoint = c & 0x07; }
        bool valid = length != 0 && i + length <= text.size();
        for (size_t k = 1; valid && k < length; k++)
        {
            const auto continuation = static_cast<unsigned char>(text[i + k]);
            if ((continuation & 0xC0) != 0x80) { valid = false; }
            else { codepoint = (codepoint << 6) | (continuation & 0x3F); }
        }
        if (valid && (
            (length == 2 && codepoint < 0x80) ||
            (length == 3 && codepoint < 0x800) ||
            (length == 4 && codepoint < 0x10000) ||
            codepoint > 0x10FFFF ||
            (codepoint >= 0xD800 && codepoint <= 0xDFFF)))
        {
            valid = false;
        }
        if (valid)
        {
            out.append(text.substr(i, length));
            i += length;
        }
        else
        {
            out.append("\\ufffd");
            i++;
        }
    }
    out.push_back('"');
    return out;
}

std::string sqf::cli::strip_ansi(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); i++)
    {
        if (text[i] != '\x1B')
        {
            out.push_back(text[i]);
            continue;
        }
        if (i + 1 < text.size() && text[i + 1] == '[')
        {
            // CSI: ESC [ parameters/intermediates final-byte (0x40-0x7E)
            i += 2;
            while (i < text.size() && !(text[i] >= 0x40 && text[i] <= 0x7E)) { i++; }
        }
        else if (i + 1 < text.size() && text[i + 1] >= 0x40 && text[i + 1] <= 0x5F)
        {
            i++; // Two-character escape sequence.
        }
    }
    return out;
}

long long sqf::cli::observed_exit_code(int exit_code)
{
#ifdef _WIN32
    return static_cast<long long>(static_cast<uint32_t>(exit_code));
#else
    return static_cast<long long>(exit_code & 0xFF);
#endif
}

void sqf::cli::write_unimplemented_summary(std::ostream& out, const report_logger& logger)
{
    auto entries = logger.unimplemented();
    size_t calls = 0;
    size_t width = 0;
    for (auto& entry : entries)
    {
        calls += entry.count;
        width = std::max(width, entry.command.length());
    }
    out << "Unimplemented commands called: " << entries.size() << " distinct, " << calls << " calls" << std::endl;
    for (auto& entry : entries)
    {
        out << std::right << std::setw(8) << entry.count << "  "
            << std::left << std::setw(static_cast<int>(width)) << entry.command << "  first at ";
        if (entry.file.empty())
        {
            out << "<unknown location>";
        }
        else
        {
            out << entry.file << ":" << entry.line << ":" << entry.column;
        }
        out << std::right << std::endl;
    }
}

bool sqf::cli::write_json_report(
    const std::string& path,
    std::string_view version,
    int exit_code,
    const report_logger& logger,
    const compile_check_summary* compile_check,
    std::string& error)
{
    std::filesystem::path target(path);
    std::error_code ec;
    if (target.has_parent_path() && !std::filesystem::exists(target.parent_path(), ec))
    {
        std::filesystem::create_directories(target.parent_path(), ec);
    }

    std::ostringstream out;
    bool errors_truncated = false;
    bool warnings_truncated = false;
    auto errors = logger.errors(errors_truncated);
    auto warnings = logger.warnings(warnings_truncated);

    out << "{\n";
    out << "  \"sqfvm\": " << json_quote(version) << ",\n";
    out << "  \"exitCode\": " << observed_exit_code(exit_code) << ",\n";
    out << "  \"counts\": {"
        << "\"fatal\": " << logger.count(loglevel::fatal)
        << ", \"error\": " << logger.count(loglevel::error)
        << ", \"warning\": " << logger.count(loglevel::warning)
        << ", \"info\": " << logger.count(loglevel::info)
        << "},\n";
    out << "  \"errors\": ";
    write_entries(out, errors, "  ");
    out << ",\n";
    if (errors_truncated)
    {
        out << "  \"errorsTruncated\": true,\n";
    }
    out << "  \"warnings\": ";
    write_entries(out, warnings, "  ");
    out << ",\n";
    if (warnings_truncated)
    {
        out << "  \"warningsTruncated\": true,\n";
    }

    auto unimplemented = logger.unimplemented();
    out << "  \"unimplemented\": ";
    if (unimplemented.empty())
    {
        out << "[]";
    }
    else
    {
        out << "[\n";
        for (size_t i = 0; i < unimplemented.size(); i++)
        {
            auto& entry = unimplemented[i];
            out << "    {\"command\": " << json_quote(entry.command)
                << ", \"count\": " << entry.count
                << ", \"file\": " << json_quote(entry.file)
                << ", \"line\": " << entry.line
                << ", \"column\": " << entry.column
                << "}" << (i + 1 < unimplemented.size() ? ",\n" : "\n");
        }
        out << "  ]";
    }

    if (compile_check != nullptr)
    {
        out << ",\n";
        out << "  \"compileCheck\": {\n";
        out << "    \"files\": " << compile_check->results.size() << ",\n";
        out << "    \"failed\": " << compile_check->failed() << ",\n";
        out << "    \"excluded\": " << compile_check->excluded << ",\n";
        out << "    \"results\": ";
        if (compile_check->results.empty())
        {
            out << "[]\n";
        }
        else
        {
            out << "[\n";
            for (size_t i = 0; i < compile_check->results.size(); i++)
            {
                auto& result = compile_check->results[i];
                out << "      {\"file\": " << json_quote(result.file)
                    << ", \"ok\": " << (result.ok ? "true" : "false");
                if (result.errors_truncated)
                {
                    out << ", \"errorsTruncated\": true";
                }
                out << ", \"errors\": ";
                write_entries(out, result.errors, "      ");
                out << "}" << (i + 1 < compile_check->results.size() ? ",\n" : "\n");
            }
            out << "    ]\n";
        }
        out << "  }";
    }
    out << "\n}\n";

    // Binary mode: the report is UTF-8 with "\n" line endings everywhere.
    std::ofstream file(target, std::ios::out | std::ios::trunc | std::ios::binary);
    if (!file.is_open())
    {
        error = "cannot open '" + path + "' for writing";
        return false;
    }
    auto content = out.str();
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    file.close();
    if (!file)
    {
        error = "failed to write '" + path + "'";
        return false;
    }
    return true;
}
