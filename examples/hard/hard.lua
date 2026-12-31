-- hard.lua: sample script edited with DistImGuiColorTextEdit (IPLUGIN) and executed/debugged
-- through DistImGuiLua (IPLUGIN). Click "Increment" in the Lua counter window, then look at the
-- "hard script debugger" window: state.counter shows the current counter, state.history the
-- nested array and state the whole state table. Tables/arrays are captured as bounded Lua-like
-- text, so only part of a large table or array is displayed.

hard_state = hard_state or {
    counter = 0,
    clicks = 0,
    step = 1,
    last_action = "ready",
    history = {},
}
local state = hard_state

local function remember(text)
    state.history[#state.history + 1] = text
    if #state.history > 8 then
        table.remove(state.history, 1)
    end
end

imgui.SetNextWindowPos(420, 20, imgui.Cond_FirstUseEver)
imgui.SetNextWindowSize(440, 360, imgui.Cond_FirstUseEver)
if imgui.Begin("Lua counter demo") then
    imgui.Text("Counter: %d", state.counter)
    imgui.Text("Increment clicks: %d", state.clicks)
    imgui.Text("Step: %d", state.step)
    imgui.Text("Last action: %s", state.last_action)
    imgui.Separator()

    if imgui.Button("Increment") then
        state.counter = state.counter + state.step
        state.clicks = state.clicks + 1
        state.last_action = "increment"
        remember("+ " .. tostring(state.step) .. " -> " .. tostring(state.counter))
        print("increment: counter=" .. tostring(state.counter) .. " clicks=" .. tostring(state.clicks))
    end
    imgui.SameLine()
    if imgui.Button("Reset") then
        state.counter = 0
        state.last_action = "reset"
        remember("reset")
        print("reset: counter=0")
    end
    imgui.SameLine()
    local changed, step = imgui.SliderFloat("Step", state.step, 1.0, 10.0, "%.0f")
    if changed then
        state.step = math.floor(step + 0.5)
        state.last_action = "step"
        remember("step " .. tostring(state.step))
    end

    imgui.Separator()
    imgui.TextUnformatted("History:")
    for index, item in ipairs(state.history) do
        imgui.Text("%d: %s", index, item)
    end
end
imgui.End()

-- Watched expressions for the debugger: dotted and indexed access is supported (for example
-- state.counter, state.history[1], state["last_action"]) as well as the whole state table.
-- Tables/arrays are formatted as bounded Lua-like text. Capture happens after "@debug-line".
-- @debug-line
