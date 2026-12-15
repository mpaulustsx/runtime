// Weather (ops_world.cpp). No weather is simulated: the set commands move
// overcast, rain, fog and rainbow linearly to their targets over the
// transition time on the clock time reads, 0 applies a change at once and
// forceWeatherChange completes every pending change. The tests run in
// order and share the weather state; the waits stay short because the
// whole file has to finish within the test runner's --max-runtime.
[
    ["assertEqual", ["the start values are those of a new Eden mission", {
        [overcast, overcastForecast, rain, fog, fogForecast, fogParams, rainbow, nextWeatherChange]
    }], [0.3, 0.3, 0, 0, 0, [0, 0, 0], 0, 0]],

    // ---- instant changes
    ["assertEqual", ["0 setOvercast changes overcast at once", { 0 setOvercast 0.7; [overcast, overcastForecast] }], [0.7, 0.7]],
    ["assertEqual", ["0 setRain changes rain at once", { 0 setRain 0.4; rain }], 0.4],
    ["assertEqual", ["0 setFog changes fog at once", { 0 setFog 0.25; [fog, fogForecast] }], [0.25, 0.25]],
    ["assertEqual", ["0 setRainbow changes the rainbow at once", { 0 setRainbow 0.6; rainbow }], 0.6],
    ["assertEqual", ["a negative transition time is an instant change", { -5 setRain 0.3; rain }], 0.3],
    ["assertEqual", ["values are clamped to 0..1", {
        0 setOvercast 2; private _o = overcast;
        0 setRain -1; private _r = rain;
        0 setFog 7; private _f = fog;
        0 setRainbow -0.5;
        [_o, _r, _f, rainbow]
    }], [1, 0, 1, 0]],
    ["assertNil", ["the setters return nothing", { 0 setOvercast 0.5 }]],

    // ---- setFog array form and fogParams
    ["assertEqual", ["setFog [value, decay, base] is read back by fogParams", {
        0 setFog [0.5, 0.1, 30];
        [fog, fogForecast, fogParams]
    }], [0.5, 0.5, [0.5, 0.1, 30]]],
    ["assertEqual", ["setFog with a number keeps the decay and base", { 0 setFog [0.5, -0.2, 60]; 0 setFog 0.2; fogParams }], [0.2, -0.2, 60]],
    ["assertEqual", ["setFog array values are clamped to their ranges", { 0 setFog [2, -3, 9000]; fogParams }], [1, -1, 5000]],

    // ---- timed changes, forecasts, nextWeatherChange, forceWeatherChange
    ["assertEqual", ["a timed setOvercast only sets the forecast for now", {
        0 setOvercast 0;
        1000 setOvercast 1;
        [overcast < 0.01, overcastForecast, nextWeatherChange]
    }], [true, 1, 0]],
    ["assertEqual", ["forceWeatherChange completes the pending overcast change", { forceWeatherChange; [overcast, overcastForecast] }], [1, 1]],
    ["assertEqual", ["a timed setFog sets nextWeatherChange to its transition time", {
        0 setFog 0;
        100 setFog [0.4, 0.05, 10];
        private _next = nextWeatherChange;
        [_next > 99 && {_next <= 100}, fog < 0.01, fogForecast]
    }], [true, true, 0.4]],
    ["assertEqual", ["forceWeatherChange completes every change and clears nextWeatherChange", {
        0 setRain 0; 500 setRain 0.8;
        0 setRainbow 0; 500 setRainbow 0.5;
        forceWeatherChange;
        [fog, fogParams, rain, rainbow, nextWeatherChange]
    }], [0.4, [0.4, 0.05, 10], 0.8, 0.5, 0]],
    ["assertEqual", ["a new change replaces a pending one and starts from the current value", {
        0 setOvercast 0.2;
        1000 setOvercast 1;
        0 setOvercast 0.5;
        [overcast, overcastForecast]
    }], [0.5, 0.5]],
    ["assertTrue", ["a timed change moves the value part of the way after part of the time", {
        0 setRain 0;
        10 setRain 1;
        private _end = time + 0.05;
        while { time < _end } do {};
        rain > 0 && { rain < 0.5 }
    }]],
    ["assertEqual", ["a timed change reaches its target once the time has passed", {
        0 setFog 0;
        0.05 setFog 0.6;
        private _end = time + 0.1;
        while { time < _end } do {};
        [fog, nextWeatherChange]
    }], [0.6, 0]],
    ["assertTrue", ["a change that interrupts another starts where that one got to", {
        0 setOvercast 0;
        0.05 setOvercast 1;
        private _end = time + 0.1;
        while { time < _end } do {};
        1000 setOvercast 0;
        overcast > 0.99
    }]]
]
