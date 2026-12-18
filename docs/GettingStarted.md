# Getting Started {#GettingStarted}

This guide shows how to open a session to Simucube Tuner and how to use each part of the API.

For the feature overview, see [Features](@ref Features). For build and link instructions, see
[INTEGRATION.md](INTEGRATION.md).

## Before you start

- Windows. There is no support for other operating systems.
- C++17 or newer.
- Simucube Tuner must run on the same PC. Tuner is the backend of this API. For the supported Tuner
  version, see "Check the Tuner version" below.
- A Simucube device must be connected for the device parts of this guide.

## Check the Tuner version

[ApiCore::getBackendVersion](@ref sc_api::ApiCore::getBackendVersion) gives the version of the running
Tuner. It needs no session, so it works also when no session opens. `sc_api::k_min_backend_version`
is the oldest Tuner version that this API version supports. An older Tuner can still give a session,
but features of this API version can be missing. Tell the user to update Tuner.

An empty result does not always mean that Tuner does not run: this API can also fail to read the
version. If [ApiCore::openSession](@ref sc_api::ApiCore::openSession) then returns
`ResultCode::error_incompatible`, Tuner and this API version do not match.

```cpp
#include <sc-api/api_core.h>

#include <iostream>

// Empty when no version is available now, for example when Tuner does not run or is starting.
// Check it first: an empty value compares less than every version.
if (auto backend_version = sc_api::ApiCore::getBackendVersion();
    backend_version && *backend_version < sc_api::k_min_backend_version) {
    const auto& min = sc_api::k_min_backend_version;
    std::cerr << "Update Simucube Tuner to " << min.major << '.' << min.minor << '.' << min.patch << " or newer.\n";
}
```

With an open session, [Session::getBackendVersion](@ref sc_api::Session::getBackendVersion) gives the
version of the Tuner that opened the session. It is never empty; 0.0.0 means that Tuner does not report
its version.

## Open a session

A session is one connection to Tuner. Almost every other function needs a session.

Two entry points are available. [Api](@ref sc_api::Api) starts a background thread that opens the
session and keeps its state up to date. [ApiCore](@ref sc_api::ApiCore) does the same work without a
thread, and then the application must call [Session::poll](@ref sc_api::Session::poll) or
[Session::runUntilStateChanges](@ref sc_api::Session::runUntilStateChanges) itself. Use `Api` unless
the application needs that control.

A new session starts in `SessionState::connected_monitor`. This state is read-only. It gives
device info, variables and sim data.

Create an [EventQueue](@ref sc_api::util::EventQueue) to learn when the state changes.

```cpp
#include <sc-api/api.h>
#include <sc-api/events.h>

#include <chrono>
#include <iostream>

sc_api::Api api;
auto        event_queue = api.createEventQueue();

std::shared_ptr<sc_api::Session> session;

auto timeout = std::chrono::steady_clock::now() + std::chrono::seconds(10);
while (auto event = event_queue->tryPopUntil(timeout)) {
    if (auto* changed = sc_api::event::getIfSessionStateChanged(&event)) {
        if (changed->state == sc_api::SessionState::connected_monitor) {
            session = changed->session;
            break;
        }
    }
}

if (!session) {
    std::cerr << "No session in 10 s. Make sure that Simucube Tuner runs.\n";
    return 1;
}
```

A session never returns from `SessionState::session_lost` to a connected state. If the session is
lost, discard every handle to it. `Api` then opens a new session, and a new
`SessionStateChanged` event carries it.

@note Many things are valid only inside one session. Do not store a device session id in a
configuration file. Store the device UID instead.

## Enable control

Force feedback, telemetry and sim data need control access. Register the API user to get it.

[NoAuthControlEnabler](@ref sc_api::NoAuthControlEnabler) registers the user. It registers again
automatically after a reconnect. Keep the object alive for as long as control is needed.

```cpp
sc_api::ApiUserInformation user_info;
user_info.display_name   = "My Simulator";
user_info.author         = "Example Ltd";
user_info.version_string = "1.0";
user_info.type           = "game";
user_info.path           = "";

// The id name identifies this application to Tuner. Max 16 characters.
// Keep it the same between runs, because Tuner reuses the state that belongs to it.
sc_api::NoAuthControlEnabler control_enabler(
    &api,
    sc_api::Session::control_telemetry | sc_api::Session::control_ffb_effects,
    "my_simulator",
    user_info);
```

Request only the flags that the application uses:

| Flag | What it permits |
| ---- | --------------- |
| `control_ffb_effects` | Effect pipelines |
| `control_telemetry` | Telemetry update groups |
| `control_sim_data` | Sim data updates |
| `control_display` | LED control and dashboard streaming |

The session reaches `SessionState::connected_control` when the backend accepts the registration.
Wait for that state before you send commands, telemetry or effects. The `control_flags` field of
the `SessionStateChanged` event tells which flags the backend granted.

## Read device info

Device info lists the connected devices, their controls and their feedbacks. It holds no fast
changing values.

```cpp
#include <sc-api/device_info.h>

std::shared_ptr<sc_api::device_info::FullInfo> device_info = session->getDeviceInfo();

std::cout << device_info->getDeviceCount() << " devices connected\n";
for (const sc_api::device_info::DeviceInfo& device : *device_info) {
    std::cout << "uid: " << device.getUid()
              << " session id: " << device.getSessionId().id
              << " role: " << toString(device.getRole()) << '\n';
}
```

Search by capability, not by device model. Then the code also works with devices that arrive
later.

```cpp
// Find every ActivePedal. A search for the brake role also finds passive pedals.
auto pedals = device_info->findAllByFilter([](const sc_api::device_info::DeviceInfo& device) {
    return device.hasFeedbackType(sc_api::device_info::FeedbackType::active_pedal);
});
```

Tuner replaces the whole device info when a device connects or disconnects, or when a role, an
input mapping or a configuration changes. A `DeviceInfoChanged` event signals this. Call
`getDeviceInfo` again to get the new data.

See `examples/device_info.cpp` for a complete program.

## Read variables

Variables are the values that change often: pedal force, pedal position and the active telemetry
values. They are read-only.

[Session::getVariables](@ref sc_api::Session::getVariables) returns a snapshot of the definitions.
Each definition holds a direct pointer into shared memory, so a read costs one dereference.

```cpp
#include <sc-api/variable_references.h>
#include <sc-api/variables.h>

sc_api::VariableDefinitions variables = session->getVariables();

sc_api::DeviceSessionId pedal_id = pedals.front()->getSessionId();

const float* force    = variables.findValuePointer(sc_api::variable::activepedal::force, pedal_id);
const float* position = variables.findValuePointer(sc_api::variable::activepedal::pedal_face_pos_mm, pedal_id);

if (force && position) {
    std::cout << "force: " << *force << " N, position: " << *position << " mm\n";
}
```

`findValuePointer` returns `nullptr` when no variable matches. A variable exists only when a
device that supplies it is connected. Therefore always test the pointer.

The pointers stay valid as long as the `sc_api::Session` object exists. `VariableDefinitions`
holds a handle to the session, so the pointers above stay valid at least as long as `variables`.
Pass the session shared pointer together with the value pointers in more complex code.

To list every variable without knowledge of its type, use
[invokeWithValueType](@ref sc_api::invokeWithValueType):

```cpp
for (const sc_api::VariableDefinition& def : variables) {
    std::cout << def.name << " (" << def.type.toString() << "): ";
    sc_api::invokeWithValueType(def.type, def.value_ptr, [](auto value) {
        if constexpr (sc_api::isRevisionCountedArrayRef(value)) {
            std::cout << "<array>";
        } else {
            std::cout << value;
        }
    });
    std::cout << '\n';
}
```

The backend writes each variable atomically. It does not sample different variables at the same
instant. Two values can therefore be up to 2 ms apart. Average latency is less than 1 ms.

During one session the backend only adds definitions. It never changes or removes one. A
`VariableDefinitionsChanged` event signals that new variables are available.

See `examples/variable_definitions.cpp` and `examples/pedal_state.cpp` for complete programs.

## Read input events

Variables give the last value of an input. A press and a release between two reads are lost.
[InputEventReader](@ref sc_api::InputEventReader) reports each button transition instead, and the
state of a touch panel each time the device reports it. The session needs no control access.

The reader delivers no history. `open()` starts after the newest event. This example logs resolved
events. `examples/input_events.cpp` shows how to keep input state, start press and release
actions and track touch contact points, with recovery after a loss.

```cpp
#include <sc-api/input_events.h>

#include <chrono>
#include <thread>

sc_api::InputEventReader reader(session);
if (!reader.open()) {
    return;  // The session is lost, or the stream is not available.
}

sc_api::InputEvent events[64];

while (reader.isValid()) {
    sc_api::InputEventReader::ReadResult result = reader.read(events, 64);

    if (result.lost != 0) {
        std::cout << "lost " << result.lost << " events\n";  // This call returned no events.
    }

    // Resolve the events with device info taken after the read call.
    std::shared_ptr<sc_api::device_info::FullInfo> info = session->getDeviceInfo();
    for (uint32_t i = 0; i < result.count; ++i) {
        const sc_api::InputEvent& event = events[i];
        const sc_api::DeviceSessionId device_id{event.device_session_id};
        const sc_api::TouchEventPayload* touch =
            sc_api::getEventPayload<sc_api::TouchEventPayload>(&event);

        auto device = info->getBySessionId(device_id);
        if (!device || (!touch && !device->getInputByEventId(event.input_id))) {
            // Refresh once for an event that does not resolve, then ignore it.
            info   = session->getDeviceInfo();
            device = info->getBySessionId(device_id);
        }
        if (!device) {
            continue;
        }
        if (touch) {
            if (std::optional<sc_api::TouchPosition> tap = sc_api::getSingleFingerTap(event)) {
                std::cout << device->getUid() << " tap at " << tap->x << ',' << tap->y << '\n';
            }
            continue;
        }
        // A button event names the input by its event_id.
        const sc_api::device_info::Input& input = device->getInputByEventId(event.input_id);
        if (!input) {
            continue;
        }
        const bool pressed = event.type == sc_api::InputEventType::button_pressed;
        std::cout << device->getUid() << ' ' << input.id << (pressed ? " pressed" : " released")
                  << '\n';
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(5));
}
```

`read` does not block. It gives the events oldest first. Read `lost` before `count`, because a
call that reports a loss returns no events. The lost count stops at its maximum value, so use it
as an indication, not as an exact number.

A button event names an input by its [event_id](@ref sc_api::device_info::Input::event_id), and
[getInputByEventId](@ref sc_api::device_info::DeviceInfo::getInputByEventId) resolves it. Every
digital input is a button, also a direction of a directional control such as a D-pad. The control
of such an input has the type `dir_4way`, and the
[direction](@ref sc_api::device_info::Input::direction) of the input tells which direction it is.
A touch event resolves by its device alone, and
its payload is a [TouchEventPayload](@ref sc_api::TouchEventPayload). Ignore an event that does
not resolve after one refresh of device info.

An event also carries the HID input that the input was mapped to when the event happened.
[decodeHidIndex](@ref sc_api::decodeHidIndex) reads it from `hid_index`:

```cpp
if (std::optional<sc_api::HidIndex> hid = sc_api::decodeHidIndex(event.hid_index)) {
    if (hid->kind == sc_api::HidIndexKind::button) {
        // hid->index indexes DeviceInfo::getHidButtonInput()
    } else if (hid->kind == sc_api::HidIndexKind::hat) {
        // hid->index indexes DeviceInfo::getHidHatInput()
        const auto direction = static_cast<sc_api::device_info::HatDirection>(hid->direction);
    }
}
```

The result is empty when the input has no HID input, and for a kind that this API version does not
know. Range-check the index against its list. Both lists are those of the event's device. If the
list is empty, use the list of the device that `getParentSessionId()` names: the SC-link Hub
reports the HID buttons and HID hats of a wireless wheel. What an input is on the device tells
nothing about the HID input that it drives: any button can drive a HID hat direction.

An event reports the new state of one input. To get the complete state, read the baseline: the
bit variable that [variable](@ref sc_api::device_info::Input::variable) names for each input. The
`event_id` of an input, and the `input_id` of its events, is the source id: the number that the
device sends for the input, before the user's mapping in Tuner. `sc_api::decodeSourceId` reads it:
the ids 0 to 127 are buttons, whose state is also in the `digital_inputs0` to `digital_inputs3`
variables, and the ids 128 to 159 are the directions of four hats, whose state is also in the
`hat_inputs0` to `hat_inputs3` variables. The
[InputEventReader](@ref sc_api::InputEventReader) documentation lists the rules that keep your own
state correct.

A session loss invalidates the reader, and
[isValid](@ref sc_api::InputEventReader::isValid) returns false. Create a new reader on the new
session.

See `examples/input_events.cpp` for a complete program.

## Send telemetry

Telemetry carries simulator values to Tuner and to the devices. The devices use these values for
their built-in effects.

Group the values that change together into one
[TelemetryUpdateGroup](@ref sc_api::TelemetryUpdateGroup). Configure the group once, then send it
repeatedly. Put rarely changing values in a separate group, because a group always sends every
value in it.

```cpp
#include <sc-api/telemetry.h>
#include <sc-api/telemetry_references.h>

// The group id must be unique within the application.
sc_api::TelemetryUpdateGroup group{0};

sc_api::Telemetry physics_running(sc_api::telemetry::physics_running, true);
sc_api::Telemetry engine_rpm(sc_api::telemetry::engine_rpm, 0.0f);

group.add({&physics_running, &engine_rpm});

// Resolve the names against the session. Repeat this after every reconnect.
group.configure(session->getTelemetries());

// Then, on every physics step:
engine_rpm.setValue(5400.0f);
group.send();
```

Call `configure` again on every new session, because telemetry definitions are session specific.

@note A telemetry is identified by its name and its value type. Both must match the definition,
or `configure` cannot resolve the telemetry.

## Generate force feedback effects

An effect pipeline sends timestamped offset samples to one device. The device interpolates
between the samples. It adds the result to the offsets from the built-in effects and from the
other pipelines.

Each device has four pipeline slots. Every slot can use its own offset type, gain and filter.

```cpp
#include <sc-api/ffb.h>
#include <sc-api/time.h>

sc_api::PipelineConfig config;
config.offset_type = sc_api::OffsetType::force_N;

sc_api::FfbPipeline pipeline(session, pedal_id);
pipeline.configure(config);
```

These offset types are available for an ActivePedal:

| Offset type | Meaning |
| ----------- | ------- |
| `force_N` | Force offset in newtons. `50.0` needs 50 N more force to hold the pedal in place. |
| `force_relative` | Force offset relative to the measured pedal face force. `-0.5` makes the pedal 50% softer. |
| `position_mm` | Millimeter offset of the whole force curve. `1.0` moves the rest position 1 mm towards the driver. |

A wheelbase uses `torque_Nm` or `torque_relative` instead.

Send the samples as sets. A set has a start time and a fixed time between its samples. A later
set overwrites an earlier one where the sample times overlap, and the device makes the transition
smooth. The device ignores a sample that arrives after its own start time.

```cpp
constexpr unsigned k_sample_count = 2;
float              samples[k_sample_count] = {2.0f, 2.0f};

// Give the samples 5 ms to reach the device.
auto start = sc_api::Clock::now() + std::chrono::milliseconds(5);

// Each sample plays for 10 ms if no later set arrives.
if (!pipeline.generateEffect(start, std::chrono::milliseconds(10), samples, k_sample_count)) {
    std::cerr << "Pipeline is not active\n";
}
```

Use two or more samples per set. One sample per set produces a sawtooth shape when the next set
arrives after the start time.

Do not call `Clock::now()` for every set in production code. Keep the previous end time and
increase it at a fixed rate instead. PC side scheduling jitter then cannot reach the effect.
Compare that time against the real time at regular intervals, because a long run makes the two
drift apart. Samples then arrive too early or too late.

See `examples/effect_pipelines.cpp` for a complete program.

## Give sim data

Sim data describes the running game and the current play session. Tuner uses it to recognize the
game and the vehicle.

Build an update with [SimDataUpdateBuilder](@ref sc_api::sim_data::SimDataUpdateBuilder). One builder
type exists for each section. A builder only accepts the properties of its own section.

```cpp
#include <sc-api/sim_data.h>
#include <sc-api/sim_data_builder.h>

using namespace sc_api::sim_data;

SimDataUpdateBuilder update("example-sim", true);

SimBuilder sim;
sim.set(sc_api::sim_data::sim::name, "Example Sim");
update.buildAndSet(sim);

VehiclesBuilder vehicles;
VehicleBuilder  vehicle;
vehicle.set(sc_api::sim_data::vehicle::name, "Example Vehicle 5000");
vehicle.set(sc_api::sim_data::vehicle::engine_idle_rpm, 1000);
vehicle.set(sc_api::sim_data::vehicle::engine_redline_rpm, 9000);
vehicles.buildAndAdd("example-vehicle", vehicle);
update.buildAndSet(vehicles);

session->blockingReplaceSimData(update);
```

`blockingReplaceSimData` replaces the whole document.
[Session::blockingUpdateSimData](@ref sc_api::Session::blockingUpdateSimData) replaces only the
values that the builder names and keeps the rest. Both have an `async` variant.

To read sim data, call [Session::getSimData](@ref sc_api::Session::getSimData). Every getter returns
`std::nullopt` or `nullptr` when the simulator does not supply that property.

```cpp
#include <sc-api/sim_data.h>

if (auto sim_data = session->getSimData()) {
    if (const auto* vehicle = sim_data->getPlayerVehicle()) {
        std::cout << "vehicle: " << vehicle->getName() << '\n';

        if (auto redline = vehicle->get(sc_api::sim_data::vehicle::engine_redline_rpm)) {
            std::cout << "redline: " << *redline << '\n';
        }
    }
}
```

See `examples/overview.cpp` for a complete program.

## Control LEDs

[LedControl](@ref sc_api::LedControl) sets the RGB lights of one device. Request the
`control_display` flag for it.

First declare which lights this application controls. Then set their colors. The color order
matches the index order.

```cpp
#include <sc-api/led_control.h>

#include <algorithm>

auto device_with_leds = device_info->findFirstByFilter([](const sc_api::device_info::DeviceInfo& d) {
    return d.hasFeedbackType(sc_api::device_info::FeedbackType::rgb_light);
});

if (device_with_leds) {
    sc_api::LedControl led_control(session, device_with_leds->getSessionId());

    std::vector<uint32_t> indices;
    for (const auto& light : device_with_leds->getRgbLights()) {
        indices.push_back(light.index);
    }
    std::sort(indices.begin(), indices.end());

    std::vector<sc_api::RgbColor> colors(indices.size(), sc_api::RgbColor{255, 0, 0});
    led_control.setControlledLedsAndColors(indices.data(), colors.data(),
                                           static_cast<unsigned>(indices.size()));
}
```

`clearLeds` turns the lights off but keeps control. `releaseControl` gives the lights back to
other controllers.

See `examples/led_control.cpp` for a complete program.

## Stream dashboard frames

[DashStreamer](@ref sc_api::DashStreamer) sends dashboard frames to a wheel display through shared
memory.

Streaming needs control access. Register with
[NoAuthControlEnabler](@ref sc_api::NoAuthControlEnabler) first (see Enable control above) and
request `control_display`. Older Tuner versions do not grant `control_display`, but they still
allow streaming for any control registration.

Find the target display through device info. A device that can show streamed frames has a
feedback of type `screen`. [ScreenFeedback](@ref sc_api::device_info::ScreenFeedback) gives the frame
size and the pixel format. Do not hardcode these values.

```cpp
#include <sc-api/dash_stream.h>
#include <sc-api/device_info.h>

auto wheel = device_info->findFirstByFilter([](const sc_api::device_info::DeviceInfo& device) {
    return device.hasFeedbackType(sc_api::device_info::FeedbackType::screen);
});

if (wheel) {
    sc_api::device_info::ScreenFeedback screen = wheel->getScreens().front();

    sc_api::DashStreamer streamer(session, wheel->getSessionId().id);

    // Render screen.width * screen.height pixels in screen.pixel_format.
    // The only current format is rgb565: one uint16_t for each pixel.
    sc_api::FrameResult result = streamer.streamFrame(screen.width, screen.height, rgb565_pixels);
    if (result == sc_api::FrameResult::dropped) {
        // The backend has not consumed the previous frame yet. This is normal when you submit
        // faster than the device displays: the frame is skipped and the next one replaces it.
    }

    streamer.stop();  // Before the streamer is destroyed.
}
```

Ownership is newest-wins: a streamer that resumes sending frames after being idle preempts the
current owner. When the owner stops, the display falls back to the most recently active remaining
streamer instead of leaving streaming mode. A demoted streamer keeps its place in that fallback
order only by continuing to send frames — pausing while demoted drops it out, so it preempts again
on resume. Non-owner frames are still consumed and acknowledged; check ownership with `isOwner()`,
not the `streamFrame` return value.
[DashStreamer::getStreamFeedback](@ref sc_api::DashStreamer::getStreamFeedback) reports ownership and
how many frames the device decoded. Poll the feedback about once per second. Do not poll it for every
frame. From the feedback you can compute the device frame rate. You can lower your submit rate
toward it to save work, but stay above it.

The streamer connects to the backend on the first `streamFrame` call, and that call can block.
To detect a connection failure before the first frame, call
[DashStreamer::open](@ref sc_api::DashStreamer::open) first.

A session loss invalidates the streamer, and `isValid` returns false. Create a new `DashStreamer`
for the new session. Find the device again, because the device session id can change.

See `examples/dash_stream.cpp` for a complete program.

## Stop button touches from moving the mouse

A wheel with a touch panel can move the PC mouse pointer with a touch. If your frame draws buttons,
give their [TouchArea](@ref sc_api::TouchArea) rectangles to the
[DashStreamer::streamFrame](@ref sc_api::DashStreamer::streamFrame) overload, and a touch on a button
does not move the mouse. The areas travel with the frame, so a page switch or a pop-up needs no extra
step.

```cpp
#include <sc-api/dash_stream.h>

const sc_api::TouchArea close_button{320, 260, 160, 80};  // x, y, w, h in screen pixels

// The pop-up frame shows one button.
streamer.streamFrame(screen.width, screen.height, popup_frame.data(), {close_button});
```

[ScreenFeedback::max_mouse_suppressed_areas](@ref sc_api::device_info::ScreenFeedback::max_mouse_suppressed_areas)
tells how many areas a frame takes on the screen. Design a page against that number:
`k_max_mouse_suppressed_areas` is only the most any device can report, and a list longer than the
constant is not sent.
Handle taps only while `isOwner()` is true.
Ownership tells which streamer's frames the backend forwards; it does not identify the frame on
the screen, and a touch event does not name the frame it landed on, so a tap right after an
ownership change can belong to the previous content.

See `examples/touch_areas.cpp` for a complete program.

## Where to go next

- [INTEGRATION.md](INTEGRATION.md) — build, link and compiler compatibility.
- [Python.md](Python.md) — the same topics for the Python bindings.
- `examples/game_loop.cpp` — device info, variables, telemetry and effects together in one game loop.
- The `examples/` directory of the source tree — complete C++ and Python programs.
- The class list of this reference — every public type.
