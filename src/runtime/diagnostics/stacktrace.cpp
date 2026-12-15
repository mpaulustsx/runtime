#include "stacktrace.h"
#include "../logging.h"

#include <iomanip>

std::string sqf::runtime::diagnostics::stacktrace::to_string() const
{
    std::stringstream sstream;
    int i = 0;
    if (!value.empty())
    {
        sstream << value.to_string_sqf() << std::endl;
    }
    for (auto& frame : frames)
    {
        // Frames that have not started yet (eg. queued event handlers below
        // the one that failed) or have no instructions at all have no
        // current instruction: diag_info_from_position handles every state.
        auto info = frame.diag_info_from_position();
        auto globals = frame.globals_value_scope();
        std::string_view globals_name = globals ? globals->scope_name() : std::string_view{};
        sstream <<
            "<" << std::setw(3) << ++i << " of " << frames.size() << "> " <<
            LogLocationInfo(info).format() <<
            "[" << (globals_name.empty() ? "SCOPENAME-NA" : globals_name) << "] " <<
            "[" << (frame.scope_name().empty() ? "SCOPENAME-EMPTY" : frame.scope_name()) << "]" << std::endl <<
            info.code_segment << std::endl;
    }
    return sstream.str();
}
