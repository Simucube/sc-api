# Simucube API

Simucube API (sc-api) controls Simucube devices and reads information from them. Simucube Tuner
is the backend of the API and must run on the same PC.

With this API you can:

- read the state of the connected devices and the active telemetry values,
- generate custom force feedback effects,
- send telemetry to Tuner and to the devices,
- give and read simulator state data,
- control the RGB lights of a device,
- stream dashboard frames to a wheel display, and keep the touches on the buttons of the frames from
  moving the PC mouse pointer,
- read every button press and release, and the touch panel states, of a device as an event stream,
- check whether the running Tuner is older than this API version supports.

The implementation uses C++17 and supports only Windows. Python bindings are available.

New users start with [docs/GettingStarted.md](docs/GettingStarted.md).

# Current state of API

It is mostly focused on the needs of simulator developers and of tools that interact with the
devices directly. It has no way to edit or switch the device profiles of Tuner. That feature
arrives later, possibly with different communication methods that make external tools simpler.

Currently we attempt to keep backwards compatibility with future Tuner versions, but we do not
guarantee it yet. A newer Tuner version usually supports an older API version. An older Tuner
version does not necessarily support a newer API version, and its feature set can be limited. A
Tuner with an incompatible protocol gives no session at all. For the oldest supported Tuner version,
see "Check the Tuner version" in [docs/GettingStarted.md](docs/GettingStarted.md).

Version 1.0 will be the first stable version. From that version onwards, the ABI between the API
and Simucube Tuner stays stable. An application that is released against a stable version keeps
working, and it does not have to follow every Tuner and API update. New features arrive, and old
features stay backwards compatible.

Currently supported Tuner version: [Simucube Tuner 3.3.0](https://downloads.simucube.com/SimucubeTunerSetup-3.3.0.exe)

With the [Simucube API tools](https://downloads.simucube.com/sc-api-tools-2025-12-19.7z) you can view the available variable data, the device information and the sim data.
You can also create simple effect pipelines to test the features. The tools read all information through the API and display it.

## Device support

Support is mostly focused on ActivePedal, so that the full capabilities of this new device type are
available. Device information is also given for the connected wireless wheels and for the SC-link
Hub that handles the connection.

Limited support for SC2 arrives later. It will at least give consistent device information. Effect
pipelines for SC2 are unlikely, because its architecture and design are completely different.

# Installing and integrating

```
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=<install-dir>
cmake --build build --config Release
cmake --install build --config Release
```

The install tree keeps integration simple for all build systems:

- All headers are below one directory, `<install-dir>/include`.
- All object code is in one library, `<install-dir>/lib/sc-api`. Network code
  is already inside it.
- Package config files for CMake (`find_package(sc-api)`) and for pkg-config
  are installed too, but they are not necessary.

Configure with `-DSC_API_SHARED=ON` to build a DLL instead of a static library.

See [docs/INTEGRATION.md](docs/INTEGRATION.md) for command line examples and for
the compiler compatibility rules.

## Python bindings

The `simucube_api` package gives the features of the C++ API to Python 3.11 and newer. Install it from the source tree:

```
pip install .
```

```python
import simucube_api

with simucube_api.Api() as api:
    session = api.wait_for_session(timeout=10.0)

    device_info = session.device_info
    if device_info is not None:
        for device in device_info:
            print(f"{device.uid}  {device.session_id}  {device.role}")
```

See [docs/Python.md](docs/Python.md) for the full Python guide and `examples/python/` for usage
examples. Every class and method carries a docstring, so `help(simucube_api.Api)` works.

# Contributing

This project uses [Github issues](https://github.com/Simucube/sc-api/issues) to manage bug reports. During this phase, the API is only guaranteed to work
with the "Currently supported Tuner version" above.
Search for an existing issue about the problem first. Report only problems that occur with matching Tuner and API versions.

You can also send feature requests and questions through issues. Remember to tag the issue correctly.

Pull requests are welcome.

## Common terms

- **Session** — the connection between the API user and Simucube Tuner, which is the backend of
  the API.
    - It starts when the API user opens it. It ends when the user program exits or closes the API.
    - If Tuner closes and opens again, open a new session to receive current data.
    - Many things are valid only inside one session. A change of session makes them invalid.
- **Device session id** (`uint16_t`) — identifies a device inside one session. It can change
  between sessions. It does not change inside one session, even if the device disconnects and
  connects again.
- **Device uid** (string) — identifies the physical device. It stays the same across sessions.
- **Action** — a binary message that goes over UDP and gets no reply. Used for low latency
  telemetry and effect pipeline data.
- **Command** — a BSON request and reply protocol over TCP. Used for two-way asynchronous
  communication and for configuration.
- **Contact point** — one finger on a touch panel.
- **Touch** — starts when a contact point goes down on a touch panel with no other contact point
  down, and ends when all contact points lift. A touch event is one report of the panel state.
- **Mouse suppressed area** — a screen rectangle sent with a streamed frame. A touch that starts in
  it does not move the PC mouse pointer.


# Features {#Features}

## Device info

Device info is BSON data in shared memory. It lists the features and the information of every
connected device. It holds no fast changing data, so it stays mostly the same during a session.
Tuner replaces it when a device connects or disconnects, or when an input mapping, a device role or
a configuration changes.

### Device info data

- **Device UID** identifies a physical device, even after a device role change or a session
  restart.
- **Device session ID**, which the API uses in many places. It changes between sessions.
- The device connection hierarchy.
- The physical controls of the device, and the inputs or feedbacks that each control connects to.
  A composite control is the parent of its parts: a `funky_switch` control has a `dir_4way` child
  for its directions, a `button` child for its push and a `rot_enc` child for its encoder.
- The intended role of each input, which gives its default use.
- The physical limits of each feedback.
- The HID input that each input connects to.

## Variable data

Variables are the fast changing values from Tuner and from the connected devices. Variable
definitions are session specific.

The variables are in shared memory, and the backend writes each one atomically. It does not sample
different variables at the same instant, so two values can be up to 2 ms apart. Average latency of
variable data is less than 1 ms.

A variable definition holds:
- **name** — ASCII string, for example `ap.force_N`
- **type** — enum, for example `f32` or `i32`
- **device session id** — the device that the variable belongs to, or 0 if the variable is global

## Input events

The input event stream reports each button transition that the backend finds, and the state of a
touch panel each time the device reports it. Variables give only the last value, so a press and a
release between two reads are lost. The event stream keeps them.

A reader that stops reading for a long time loses events. The next read call reports how many, and
returns no events.

An event holds:
- **timestamp** — PC-side time of the event in `sc_api::Clock` nanoseconds. Events processed
  together can share a timestamp.
- **device session id** — the device that owns the input, normally the physical device that holds
  the control. `FullInfo::getBySessionId` finds it in [device info](#device-info), which tells what
  the inputs of the device do. A button on a wheel reports the session id of that wheel.
- **type** — `button_pressed`, `button_released` or `touch`.
- **input id** — for a button event, the `event_id` of an input of that device;
  `DeviceInfo::getInputByEventId` finds the input. The `event_id` does not change when the user
  remaps the input in Tuner. For a touch event, the index of the touch panel within the device.
- **hid index** — the HID input that the input was mapped to when the event happened, or
  `k_input_event_no_hid_index` if it had none. `decodeHidIndex` reads it. For a button event, bits
  15..12 tell the kind of the HID input:

  | Bits 15..12 | HID input | Other bits |
  |---|---|---|
  | `0x0` | HID button | 11..0: index into `DeviceInfo::getHidButtonInput()` |
  | `0x1` | HID hat direction | 11..8: `HatDirection` value (8..15 reserved). 7..0: index into `DeviceInfo::getHidHatInput()` |
  | `0x2`..`0xF` | reserved | `0xFFFF` is `k_input_event_no_hid_index` |

  Ignore a kind that you do not know, and range-check the index against its list. Both lists are
  those of the event's device. If the list is empty, use the list of the device that
  `getParentSessionId()` names: the SC-link Hub reports the HID buttons and HID hats of a wireless
  wheel.
- **payload** — empty for a button event. For a touch event, a `TouchEventPayload`, defined and
  documented in [inc/sc-api/protocol/input_events.h](inc/sc-api/protocol/input_events.h).

The `event_id` of an input is its source id: the number that the device sends for the input, before
the user's mapping in Tuner. It does not change when the user remaps the input. The source ids 0 to
127 are buttons. The source ids 128 to 159 are the directions of four hats: eight ids per hat, in
the order of the `HatDirection` values. `decodeSourceId` reads a source id. A wheel can send any of
its inputs as a hat direction, so the source id tells nothing about the control that the input is;
`Input::control` and `Input::direction` tell that.

An event changes the state of one input, and the baseline of an input is the bit variable that its
`Input::variable` names. For a wireless wheel, that variable is on the SC-link Hub.

A wheel also publishes the state of all its inputs by source id. `digital_inputs0` to
`digital_inputs3` hold the buttons, one bit per button number. `hat_inputs0` to `hat_inputs3` hold
the hat directions: one variable per hat, in which bit D is the `HatDirection` with value D. The
SC-link Hub has them as `ww.digital_inputs0` to `ww.digital_inputs3` and `ww.hat_inputs0` to
`ww.hat_inputs3` for a wireless wheel.

Every digital input of a device is a button, also a direction of a directional control such as a
D-pad or a funky switch. Device info describes the control: its `Control` has the type `dir_4way`,
and `Input::direction` tells which `HatDirection` of the control each of its inputs is. A control of
the type `hat_switch` means the same as `dir_4way`.

What an input is on the device tells nothing about the HID input that it drives. The user's mapping
in Tuner decides that: a direction of a directional control can drive a HID button, and any button
can drive a HID hat direction. Device info lists the HID buttons of the report with
`DeviceInfo::getHidButtonInput()` and its HID hat switches with `DeviceInfo::getHidHatInput()`. A
`HidHatInput` has a `HatMode` and the inputs of each of its eight `HatDirection` slots; a direction
that the mode does not report has no inputs. An event reports the input: a HID hat can still report
centered, for example while the opposite direction is also held.

Check `event.type` before you interpret `input_id`. A touch event is not a button event: its
`input_id` is a panel index, not an `event_id`.

**Migrating from a version before 0.9:** `hid_index` is no longer a plain index into
`DeviceInfo::getHidButtonInput()`. Decode it with `decodeHidIndex` before you use it: an input that
is mapped to a HID hat direction sends a button event with a `hid_index` of `0x1000` or more, which
is outside the HID button list. An `event_id` can now be 128 or more: the input is then a hat
direction, and its state is in `hat_inputs0` to `hat_inputs3` and not in `digital_inputs0` to
`digital_inputs3`. The variable that `Input::variable` names holds the state of either kind.

See [examples/input_events.cpp](examples/input_events.cpp) and the
[InputEventReader documentation](inc/sc-api/input_events.h) for more information.

## Telemetry data

Telemetry sends simulator values to Tuner and to the devices. The devices use these values to
generate their built-in ActivePedal effects. A telemetry is identified by its name and its value
type. Collect the values into telemetry update groups, and send each group as one set.

A telemetry definition holds:
- **name** — ASCII string, for example `engine_rpm`
- **type** — enum, for example `f32` or `i32`
- **numeric id** — identifies the telemetry when an update group is configured

## Effect pipelines

Effect pipelines generate custom effects for ActivePedal, and for other force feedback devices
later.

- A pipeline buffers timestamped sample data. The device plays the effect at high frequency and
  keeps it synchronized.
- Sample data of up to 20 kHz can reach the devices. The devices then transform it into effects.
- Four separate pipelines are available. Each one takes its own configuration and its own data.
- The offsets from every pipeline and from the built-in effects are added together. The sum gives
  the offsets that the control uses.

ActivePedal supports these offset types:

| Offset type | Meaning | Example |
| ----------- | ------- | ------- |
| Force offset | Newton offset to the force under the driver's foot | `50.0` needs 50 N more force to hold the pedal in place. Without it the pedal moves towards the driver. |
| Relative force offset | Force offset relative to the measured pedal face force | `-0.5` makes the pedal 50% lighter. |
| Position offset | Millimeter offset of the whole force curve movement range | `1.0` moves the rest position and the backstop 1 mm towards the driver, measured from the center of the pedal face. |

A wheelbase takes a torque offset in newton meters, or a relative torque offset.

## Sim data

Sim data gives and receives information about the current simulator state and play session.

- Tuner uses it to recognize the running game and the vehicle in use.
- API users can read the same information when another source supplies it.

The data is one BSON document in a shared memory block. Commands update it.

## LED control

LED control sets the RGB lights of an SC-link connected device. An application first declares which
lights it controls, and then sets their colors. A higher priority controller can take a light over.

## Dashboard streaming

Dashboard streaming sends frames to a wheel display through shared memory. A stream-capable
display appears in device info as a `screen` feedback. The feedback gives the frame size and the
pixel format. The only currently supported pixel format is RGB565.

The newest sender owns the device: a sender that starts or resumes sending frames takes the device
from the current owner. The backend reports ownership and display progress back to every sender.
A sender can set a target frame rate with `DashStreamer::setTargetFps`; a higher target trades picture
quality for frame rate.
Streaming needs control access: request `control_display`. Older Tuner versions do not grant it,
but they still allow streaming for any control registration.

A wheel with a touch panel can move the PC mouse pointer with a touch. A sender that draws buttons
streams its frames with mouse suppressed areas, so that a touch on a button does not move the
mouse. See "Stop button touches from moving the mouse" in
[docs/GettingStarted.md](docs/GettingStarted.md) and [examples/touch_areas.cpp](examples/touch_areas.cpp).
