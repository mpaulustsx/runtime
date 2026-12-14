#include "ops_world.h"
#include "../runtime/value.h"
#include "../runtime/logging.h"
#include "../runtime/runtime.h"
#include "../runtime/sqfop.h"
#include "../runtime/frame.h"
#include "../runtime/context.h"
#include "../runtime/d_string.h"
#include "../runtime/d_scalar.h"
#include "../runtime/d_boolean.h"
#include "../runtime/d_array.h"
#include "../runtime/d_code.h"

#include <string>

namespace err = logmessage::runtime;
using namespace sqf::runtime;
using namespace sqf::types;

namespace
{
    // = = = = = = = = = = = = = = = = Control flow = = = = = = = = = = = = = = = =
    //
    // Loops (forEach, for, while, count, select, findIf, apply, ...) run their
    // body in one frame whose exit behavior advances to the next iteration
    // once the body reaches its end. `continue` therefore pops every frame
    // stacked on top of the innermost loop body (then-blocks, switch cases,
    // called code, ...) and seeks that body to its end, which makes the
    // runtime enact the exit behavior exactly as if the body had finished
    // normally. The value the operator returns is pushed onto the loop
    // body's (now cleared) value stack and becomes the iteration's result.

    // Pops the top-most frame of the active context, dropping the values it
    // left on the value stack first so the frame below continues with only
    // its own values - the same clean-up the runtime does when a frame ends.
    void pop_frame_clean(runtime& runtime)
    {
        auto& context = runtime.context_active();
        context.clear_values();
        context.pop_frame();
    }

    value continue_impl(runtime& runtime, value::cref result, bool explicit_result)
    {
        auto& context = runtime.context_active();
        size_t frames_above = 0;
        auto it = context.frames_rbegin();
        for (; it != context.frames_rend(); ++it, ++frames_above)
        {
            auto behavior = it->exit_behavior();
            if (behavior && behavior->loop() != frame::behavior::loop_kind::none)
            {
                break;
            }
        }
        if (it == context.frames_rend())
        {
            // Arma ignores a continue outside of any loop; say so, then do
            // nothing so the surrounding code carries on.
            runtime.__logmsg(err::WarningMessage(context.current_frame().diag_info_from_position(), "continue", "Not inside of a loop, ignored."));
            return {};
        }
        auto kind = it->exit_behavior()->loop();
        for (size_t i = 0; i < frames_above; ++i)
        {
            pop_frame_clean(runtime);
        }
        context.clear_values();
        context.current_frame().seek(0, frame::seekpos::end);
        if (explicit_result)
        {
            return result;
        }
        // count/select/findIf expect a boolean per iteration: skipping an
        // iteration counts as "not matched" there.
        return kind == frame::behavior::loop_kind::predicate ? value(false) : value();
    }
    value continue_(runtime& runtime)
    {
        return continue_impl(runtime, {}, false);
    }
    value continuewith_any(runtime& runtime, value::cref right)
    {
        return continue_impl(runtime, right, true);
    }

    value breakto_string(runtime& runtime, value::cref right)
    {
        auto target_scope = right.data<d_string, std::string>();
        auto& context = runtime.context_active();
        size_t frames_above = 0;
        for (auto it = context.frames_rbegin(); it != context.frames_rend(); ++it, ++frames_above)
        {
            if (it->scope_name() == target_scope)
            {
                // Unlike breakOut, the named scope itself survives: execution
                // continues inside it, right after the statement that entered
                // the inner scopes.
                for (size_t i = 0; i < frames_above; ++i)
                {
                    pop_frame_clean(runtime);
                }
                return {};
            }
        }
        runtime.__logmsg(err::ScopeNameNotFound(context.current_frame().diag_info_from_position(), target_scope));
        return {};
    }
}

void sqf::operators::ops_world(::sqf::runtime::runtime& runtime)
{
    using namespace sqf::runtime::sqfop;

    // Control flow
    runtime.register_sqfop(nular("continue", "Skips the rest of the current iteration of the innermost loop (for, forEach, while, count, select, findIf, apply, ...) and continues with the next one. Inside count/select/findIf the skipped iteration counts as false.", continue_));
    runtime.register_sqfop(unary("continueWith", t_any(), "Skips the rest of the current iteration of the innermost loop and makes the given value the result of that iteration (e.g. the element apply collects, or the condition count/select/findIf test).", continuewith_any));
    runtime.register_sqfop(unary("breakTo", t_string(), "Breaks out of all scopes nested inside the scope named via scopeName and continues execution in that named scope, right after the statement that entered the inner scopes.", breakto_string));
}
