/**
 * @file
 * @brief Input event stream: the button transitions and touch panel states of the devices in device info.
 *
 * Polling the input variables misses a press and a release between two reads. This stream does not.
 * @see examples/input_events.cpp for a complete program.
 */

#ifndef SC_API_INPUT_EVENTS_H_
#define SC_API_INPUT_EVENTS_H_

#include <cstdint>
#include <memory>
#include <optional>

#include "sc-api/device_info.h"
#include "sc-api/protocol/input_events.h"
#include "sc-api/session.h"

namespace sc_api {

/**
 * @brief Reads the input events of a session.
 *
 * A button event reports a change of one input. To know the state of every input, read the
 * baseline: the bit variable that @ref sc_api::device_info::Input::variable "Input::variable" names
 * for each input.
 * @ref sc_api::device_info::DeviceInfo::getInputByEventId "DeviceInfo::getInputByEventId" finds
 * the input of a button event. A release event can also mean that the device became unavailable.
 *
 * Every digital input of a device is a button, also a direction of a directional control such as
 * a D-pad or a funky switch. @ref sc_api::device_info::Input::direction "Input::direction" tells
 * which direction of its control such an input is.
 *
 * The `input_id` of a button event is the source id of the input: the number that the device sends
 * for it, a button number or a direction of a hat. @ref decodeSourceId reads it. A device can send
 * any of its inputs as a hat direction, whatever control the input is.
 *
 * The `hid_index` of an event names the HID button or the HID hat direction that the input was
 * mapped to. @ref decodeHidIndex reads it. It is a snapshot from the time of the event and needs
 * no lookup. A remap between a press and its release changes the `hid_index` of the release, so
 * key press actions by `input_id`. An event reports the input: a HID hat can still report
 * centered.
 *
 * A touch event carries a @ref TouchEventPayload that @ref getEventPayload returns. It resolves by
 * `device_session_id`, and `input_id` names the panel. Touch has no baseline, because the panel
 * reports a held contact point again and again.
 *
 * A reader that does not read for a long time loses events. Read `lost` before `count`.
 *
 * @note Do not use one reader from two threads at the same time.
 * @note A reader delivers no history. @ref open starts after the newest event.
 *
 * Rules for every application:
 *
 * 1. **Read the baseline** after @ref open, when a device appears in device info, and
 *    after a read that reports a loss, before the next read. Take a new
 *    @ref sc_api::Session::getVariables "Session::getVariables" snapshot each time. If the
 *    variables of a new device are not in it yet, read its baseline when
 *    `VariableDefinitionsChanged` arrives.
 * 2. **Resolve events against device info that you take after the read call.** If an event does
 *    not resolve, refresh device info once more. Ignore the event if it still does not resolve.
 *    An event carries no device info revision. If an `event_id` moves to another input, an older
 *    event can resolve to the new input.
 *
 * Rules for an application that starts press and release actions from button events:
 *
 * 3. **Only an event starts a press action.** A baseline can hold a transition that a later event
 *    repeats.
 * 4. **End the press action of every input that the baseline shows released.**
 * 5. **A press event for an input whose press action is active ends that action first.**
 * 6. **Track the actions that you started apart from the input state.** End only an action that
 *    you started.
 * 7. **End all actions of a device when it leaves device info.** End the action of an input when
 *    the input leaves the device or another input takes its `event_id`. Do not apply pending
 *    events to a removed input. When @ref isValid turns false, discard all pending events, then end
 *    all remaining actions.
 *
 * Rules for touch events:
 *
 * 8. **A touch event is the state of the panel.** Apply it as a whole. A contact point goes down
 *    when its `points_down` bit is set and was clear in the previous event of the panel. A lift ends
 *    only a touch action you started. A tap needs no earlier event.
 * 9. **Start from a released panel**, after @ref open and when a device appears in device info.
 *    After a read that reports a loss, cancel the touch actions you started and start from a
 *    released panel again.
 * 10. **An event with `k_touch_event_cancelled` set cancels the touch actions of that panel.** End
 *    the touch actions of a device when it leaves device info or when @ref isValid turns false.
 */
class InputEventReader {
public:
    /** Result of one @ref read call. */
    using ReadResult = InputEventReadResult;

    /**
     * @brief Construct a reader for a session.
     *
     * Construction does not open the stream. Call @ref open.
     *
     * @param session Active API session.
     */
    explicit InputEventReader(std::shared_ptr<sc_api::Session> session);

    ~InputEventReader();

    InputEventReader(const InputEventReader&)            = delete;
    InputEventReader& operator=(const InputEventReader&) = delete;

    InputEventReader(InputEventReader&& other) noexcept;
    InputEventReader& operator=(InputEventReader&& other) noexcept;

    /**
     * @brief Open the stream and start after the newest event.
     *
     * A call on a reader that is already open changes nothing and returns true. Construct a new
     * reader to start again from the newest event.
     *
     * @return true if @ref read can deliver events. False when the session is lost or the stream
     *         is not available.
     */
    bool open();

    /**
     * @brief Whether this reader can deliver events.
     *
     * False before a successful @ref open, and false after the session is lost. A lost session
     * never recovers. Open a new session and construct a new reader.
     */
    bool isValid() const;

    /**
     * @brief Copy the events that this reader has not read yet.
     *
     * The call does not block. It returns the events oldest first. A call that reports a loss
     * returns no events, and each event of a later call is newer than each lost event.
     *
     * Events of a type that this version of the API does not know are filtered out. They increase
     * neither `count` nor `lost`. A call can therefore return no events while more wait. Poll
     * again. A reader that is not valid returns no events and no loss, so check @ref isValid when
     * the stream stays silent.
     *
     * @param out Array that receives the events. It must hold `max_events` events.
     * @param max_events Size of `out` in events.
     * @return `count` events written to `out`, and `lost` events of any type that this reader skipped
     *         because it fell too far behind. Lost events are never delivered. `lost` saturates, so it
     *         is an indication, not an exact number.
     */
    [[nodiscard]] ReadResult read(InputEvent* out, uint32_t max_events);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/** The payload of `event` when its type is `Payload::k_event_type`, else nullptr. The pointer points into event. */
template <typename Payload>
const Payload* getEventPayload(const InputEvent* event) {
    if (event->type != Payload::k_event_type) {
        return nullptr;
    }
    return reinterpret_cast<const Payload*>(event->payload);
}

static_assert(k_hid_index_hat_direction_count == device_info::k_hat_direction_count,
              "HidIndex::direction holds a device_info::HatDirection value");
static_assert(k_source_id_hat_direction_count == device_info::k_hat_direction_count,
              "SourceId::direction holds a device_info::HatDirection value");
static_assert(decodeSourceId(127)->kind == SourceIdKind::button && decodeSourceId(127)->index == 127);
static_assert(decodeSourceId(128)->kind == SourceIdKind::hat && decodeSourceId(128)->index == 0 &&
              decodeSourceId(128)->direction == static_cast<std::uint8_t>(device_info::HatDirection::up));
static_assert(decodeSourceId(159)->index == 3 &&
              decodeSourceId(159)->direction == static_cast<std::uint8_t>(device_info::HatDirection::up_left));
static_assert(!decodeSourceId(160));

/** Screen position of a touch contact point. */
struct TouchPosition {
    std::int16_t x;
    std::int16_t y;
};

/** Where the single-finger tap of `event` was lifted, or nullopt. Other taps are only in `points_up`. */
inline std::optional<TouchPosition> getSingleFingerTap(const InputEvent& event) {
    const TouchEventPayload* touch = getEventPayload<TouchEventPayload>(&event);
    if (touch && (touch->flags & k_touch_event_single_finger_tap) != 0) {
        for (unsigned point = 0; point < k_touch_event_max_points; ++point) {
            if (((touch->points_up >> (point + k_touch_event_tap_shift)) & 1u) != 0u) {
                return TouchPosition{touch->x[point], touch->y[point]};
            }
        }
    }
    return std::nullopt;
}

}  // namespace sc_api

#endif  // SC_API_INPUT_EVENTS_H_
