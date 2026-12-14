#pragma once
#include "../runtime/instruction_set.h"
#include "../runtime/value.h"

#include <string>
#include <vector>

namespace sqf::runtime { class runtime; }

namespace sqf::operators
{
    // A lightweight SQF event-handler registry. Events are intentionally only
    // dispatched by sqfvm_triggerEvent; engine-originated dispatch is outside
    // the VM's current world simulation scope.
    void ops_events(::sqf::runtime::runtime& runtime);

    // Read access to the registry for engine-side dispatch (eg. the UI
    // commands firing "Unload" or "LBSelChanged"): the handlers registered
    // for a target (family "control", "display", "basic", "mp", ...) or a
    // global family ("mission", ...), in the order they execute.
    struct script_event_handler
    {
        ::sqf::runtime::instruction_set code;
        ::sqf::runtime::value arguments;
        size_t id;
        std::string event;
        bool arguments_are_this;
    };
    std::vector<script_event_handler> scripted_target_event_handlers(::sqf::runtime::runtime& runtime, const std::string& family, ::sqf::runtime::value::cref target, const std::string& event);
    std::vector<script_event_handler> scripted_global_event_handlers(::sqf::runtime::runtime& runtime, const std::string& family, const std::string& event);
}
