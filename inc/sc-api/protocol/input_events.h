/**
 * @file
 * @brief Layout of the input event record and ring. Applications use sc-api/input_events.h.
 */

#ifndef SC_API_PROTOCOL_INPUT_EVENTS_H_
#define SC_API_PROTOCOL_INPUT_EVENTS_H_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>

#include "core.h"

#define SC_API_PROTOCOL_INPUT_EVENT_RING_SHM_ID      0x8c41b7d5u
#define SC_API_PROTOCOL_INPUT_EVENT_RING_SHM_VERSION 0x00000003u

namespace sc_api {

/** Cache line size that separates the ring parameters from the commit counter. Pinned ABI constant:
 *  the layout must be byte identical in the separately compiled client and backend, so this is
 *  hardcoded and not std::hardware_destructive_interference_size. */
inline constexpr std::size_t k_input_event_ring_cache_align     = 64;

/** Offset of the first slot from the start of the block. */
inline constexpr std::uint32_t k_input_event_ring_slot_offset   = 128;

/** Accepted capacity range. A power of two in this range keeps capacity x record_size below 2^32. */
inline constexpr std::uint32_t k_input_event_ring_min_capacity  = 64;
inline constexpr std::uint32_t k_input_event_ring_max_capacity  = 65536;

/** Accepted record stride range. The stride grows in multiples of 32 bytes. */
inline constexpr std::uint32_t k_input_event_record_granularity = 32;
inline constexpr std::uint32_t k_input_event_min_record_size    = 32;
inline constexpr std::uint32_t k_input_event_max_record_size    = 4096;

/** Kind of an input event. Append only: a value is never reused or given a new meaning, and a
 *  field of a payload never moves or changes its meaning. A reader ignores values it does not know. */
enum class InputEventType : std::uint16_t {
    /** Not a valid event. */
    invalid         = 0,
    /** The input went from released to pressed. Empty payload. */
    button_pressed  = 1,
    /** The input went from pressed to released. Empty payload. */
    button_released = 2,
    /** The state of one touch panel of the device. Payload: TouchEventPayload. */
    touch           = 3,
};

/** True for the event types of this API version. */
constexpr bool isKnownInputEventType(InputEventType type) {
    return type == InputEventType::button_pressed || type == InputEventType::button_released ||
           type == InputEventType::touch;
}

/** Value of `InputEvent::hid_index` when the input has no HID input. */
inline constexpr std::uint16_t k_input_event_no_hid_index = 0xffff;

/** Kind of the HID input that an `InputEvent::hid_index` names: bits 15..12 of the value. The other values are
 *  reserved, and a reader ignores a kind it does not know. */
enum class HidIndexKind : std::uint8_t {
    /** HID button. Bits 11..0: the 0-based index into `DeviceInfo::getHidButtonInput()`. */
    button = 0,
    /** HID hat direction. Bits 11..8: the `device_info::HatDirection` value. Bits 7..0: the 0-based index into
     *  `DeviceInfo::getHidHatInput()`. */
    hat    = 1,
};

inline constexpr unsigned      k_hid_index_kind_shift          = 12;
inline constexpr std::uint16_t k_hid_index_button_index_mask   = 0x0fff;
inline constexpr unsigned      k_hid_index_hat_direction_shift = 8;
inline constexpr std::uint16_t k_hid_index_hat_direction_mask  = 0x0f00;
inline constexpr std::uint16_t k_hid_index_hat_index_mask      = 0x00ff;

/** Number of `device_info::HatDirection` values. The direction values from this one up are reserved. */
inline constexpr std::uint8_t k_hid_index_hat_direction_count  = 8;

/** The HID input that an `InputEvent::hid_index` names. */
struct HidIndex {
    HidIndexKind kind;

    /** For `HidIndexKind::hat`: the `device_info::HatDirection` value of the HID hat direction. 0 for a button. */
    std::uint8_t direction;

    /** 0-based index into the list of `kind`: `DeviceInfo::getHidButtonInput()` or `DeviceInfo::getHidHatInput()`. */
    std::uint16_t index;
};

/** The HID input that `hid_index` names. nullopt for `k_input_event_no_hid_index`, for a reserved kind and for a
 *  reserved direction. Range-check `index` against the list of `kind` before you use it. */
constexpr std::optional<HidIndex> decodeHidIndex(std::uint16_t hid_index) {
    if (hid_index == k_input_event_no_hid_index) return std::nullopt;

    // The kind bits hold reserved values too, so they are compared as a number and never cast to the enum
    const unsigned kind = static_cast<unsigned>(hid_index) >> k_hid_index_kind_shift;
    if (kind == static_cast<unsigned>(HidIndexKind::button)) {
        return HidIndex{HidIndexKind::button, 0, static_cast<std::uint16_t>(hid_index & k_hid_index_button_index_mask)};
    }
    if (kind == static_cast<unsigned>(HidIndexKind::hat)) {
        const auto direction =
            static_cast<std::uint8_t>((hid_index & k_hid_index_hat_direction_mask) >> k_hid_index_hat_direction_shift);
        if (direction >= k_hid_index_hat_direction_count) return std::nullopt;
        return HidIndex{HidIndexKind::hat, direction,
                        static_cast<std::uint16_t>(hid_index & k_hid_index_hat_index_mask)};
    }
    return std::nullopt;
}

/** What a device sends a digital input as. The source id of the input tells it: the number that the device sends
 *  for the input, before the user's mapping to a HID input. */
enum class SourceIdKind : std::uint8_t {
    /** Button. The source id is the button number. */
    button = 0,
    /** Direction of a hat. The source ids of the hats follow those of the buttons, hat by hat, with one id for
     *  each `device_info::HatDirection` value in the order of the values. */
    hat    = 1,
};

/** Number of button source ids: the ids 0 to 127. */
inline constexpr std::uint16_t k_source_id_button_count        = 128;

/** Number of hats that have source ids. */
inline constexpr std::uint16_t k_source_id_hat_count           = 4;

/** Number of source ids of one hat: one for each `device_info::HatDirection` value. */
inline constexpr std::uint16_t k_source_id_hat_direction_count = 8;

/** A source id in parts. */
struct SourceId {
    SourceIdKind kind;

    /** For `SourceIdKind::hat`: the `device_info::HatDirection` value, bit `direction` of the `hat_inputs`
     *  variable. 0 for a button. */
    std::uint8_t direction;

    /** For `SourceIdKind::button`: the button number, bit `index % 32` of the `digital_inputs` variable `index / 32`.
     *  For `SourceIdKind::hat`: the 0-based hat, which the `hat_inputs` variable `index` holds. */
    std::uint16_t index;
};

/** The parts of a source id: `device_info::Input::event_id`, or `InputEvent::input_id` of a button event. nullopt
 *  for an id that is not a source id of this API version. */
constexpr std::optional<SourceId> decodeSourceId(std::uint16_t source_id) {
    if (source_id < k_source_id_button_count) return SourceId{SourceIdKind::button, 0, source_id};

    const auto hat_slot = static_cast<std::uint16_t>(source_id - k_source_id_button_count);
    if (hat_slot >= k_source_id_hat_count * k_source_id_hat_direction_count) return std::nullopt;
    return SourceId{SourceIdKind::hat, static_cast<std::uint8_t>(hat_slot % k_source_id_hat_direction_count),
                    static_cast<std::uint16_t>(hat_slot / k_source_id_hat_direction_count)};
}

/** One event record. Events carry absolute state, never a toggle. */
struct InputEvent {
    /** PC-side time of the event in sc_api::Clock nanoseconds. Events processed together can share
     *  a timestamp. 0 is not a valid timestamp. */
    std::int64_t timestamp;

    /** Device that owns the input in device_info. For a wireless wheel this is the wheel, not the
     *  SC-link Hub. */
    std::uint16_t device_session_id;

    /** InputEventType. Values outside the enum are reachable and must be ignored. */
    InputEventType type;

    /** Identifies the input within the device. The meaning is scoped to `type`. For the button
     *  types it is the source id of the input, which `decodeSourceId()` reads, and the `event_id`
     *  of an `Input` of `device_session_id` in device_info. It does not change when the user
     *  remaps the input. For `touch` it is the index of the touch panel within the device, 0 for
     *  the first. */
    std::uint16_t input_id;

    /** The HID input that the input was mapped to when the event happened, or
     *  `k_input_event_no_hid_index`. `decodeHidIndex()` reads it. For the button types:
     *
     *  - Bits 15..12 = 0x0, HID button: bits 11..0 are the index into `DeviceInfo::getHidButtonInput()`.
     *  - Bits 15..12 = 0x1, HID hat direction: bits 11..8 are the `device_info::HatDirection` value
     *    (8..15 reserved) and bits 7..0 the index into `DeviceInfo::getHidHatInput()`.
     *  - Bits 15..12 = 0x2..0xF: reserved. 0xFFFF is `k_input_event_no_hid_index`.
     *
     *  Ignore a kind that you do not know, and range-check the index against its list. Both lists
     *  are those of the event's device. If the list is empty, use the list of the device that
     *  `getParentSessionId()` names: the SC-link Hub reports the HID buttons and HID hats of a
     *  wireless wheel. The event reports the input: a HID hat can still report centered, for
     *  example while the opposite direction is also held. For `touch` it is
     *  `k_input_event_no_hid_index`. */
    std::uint16_t hid_index;

    /** Payload of `type`. */
    std::uint8_t payload[16];
};

static_assert(sizeof(InputEvent) == 32, "InputEvent must be exactly 32 bytes");
static_assert(alignof(InputEvent) == 8, "InputEvent must be 8-byte aligned so its slot words are aligned atomics");
// Field offsets are part of the ABI.
static_assert(offsetof(InputEvent, timestamp) == 0, "timestamp must be the first field");
static_assert(offsetof(InputEvent, device_session_id) == 8, "device_session_id offset is pinned");
static_assert(offsetof(InputEvent, type) == 10, "type offset is pinned");
static_assert(offsetof(InputEvent, input_id) == 12, "input_id offset is pinned");
static_assert(offsetof(InputEvent, hid_index) == 14, "hid_index offset is pinned");
static_assert(offsetof(InputEvent, payload) == 16, "payload offset is pinned");

/** Contact points a touch event can carry. */
inline constexpr std::uint8_t k_touch_event_max_points        = 3;

/** `TouchEventPayload::flags` bit: the device can move the PC mouse pointer with a touch. This touch did not, for
 *  example because it started in a mouse suppressed area. */
inline constexpr std::uint8_t k_touch_event_mouse_suppressed  = 0x01;

/** `TouchEventPayload::flags` bit: the device became unavailable; the contact points that were down were not lifted.
 *  Only set on an event with no contact point down. */
inline constexpr std::uint8_t k_touch_event_cancelled         = 0x02;

/** `TouchEventPayload::flags` bit: the tap of this event had no other contact point down from its press to its
 *  lift. Only set on an event with exactly one tap. */
inline constexpr std::uint8_t k_touch_event_single_finger_tap = 0x04;

/** Shift from the `TouchEventPayload::points_up` bit of a point to its tap bit. */
inline constexpr std::uint8_t k_touch_event_tap_shift         = 4;

/** Payload of `InputEventType::touch`: the state of the panel at the time of the event. */
struct TouchEventPayload {
    /** Event type that carries this payload. */
    static constexpr InputEventType k_event_type = InputEventType::touch;

    /** Position in pixels of the device screen: origin at the top left corner, x to the right, y down,
     *  within the size that device_info::ScreenFeedback reports. A lifted point gives the position where
     *  it was lifted. A point that is neither down nor lifted reads 0. */
    std::int16_t x[k_touch_event_max_points];

    /** Same as x. */
    std::int16_t y[k_touch_event_max_points];

    /** Bit N set on the event where contact point N is lifted. Bit N + k_touch_event_tap_shift is also
     *  set if that contact was a tap: a short touch that stayed near the position where it went down, whatever
     *  the other contact points did. */
    std::uint8_t points_up;

    /** Bit N set while contact point N is down. */
    std::uint8_t points_down;

    /** `k_touch_event_*` bits. A reader ignores a bit it does not know. */
    std::uint8_t flags;

    std::uint8_t reserved;
};

/** Size of the record this build reads. The stride in the block can differ. */
inline constexpr std::uint32_t k_input_event_size           = static_cast<std::uint32_t>(sizeof(InputEvent));

/** Slots are read and written as arrays of 64-bit words. */
inline constexpr std::uint32_t k_input_event_slot_word_size = static_cast<std::uint32_t>(sizeof(std::uint64_t));

/** Number of words in an InputEvent. Tracks sizeof(InputEvent), never the block stride. */
inline constexpr std::uint32_t k_input_event_word_count     = k_input_event_size / k_input_event_slot_word_size;

/** Header of the input event ring block. The slots follow at k_input_event_ring_slot_offset.
 *  Event e lives in slot e & (capacity - 1). */
struct alignas(k_input_event_ring_cache_align) InputEventRingShm {
    SC_API_PROTOCOL_ShmBlockHeader_t header;

    /** Slot stride in bytes. Readers MUST step by this, never by sizeof(InputEvent). */
    std::uint32_t record_size;

    /** Number of slots. Power of two. */
    std::uint32_t capacity;

    /** Pads the parameter group out to the commit counter cache line. */
    std::uint32_t reserved_[11];

    /** Count of committed events. The only sequence counter of the ring. */
    alignas(k_input_event_ring_cache_align) std::atomic<std::uint64_t> write_seq;
};

static_assert(sizeof(InputEventRingShm) == k_input_event_ring_slot_offset, "Slots must start right after the header");
static_assert(alignof(InputEventRingShm) == 64, "InputEventRingShm must be 64-byte aligned");
static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
              "The ring needs lock-free 64-bit atomics: a lock in shared memory is not usable across processes");
// Slots are indexed as arrays of atomic words, so the word must be exactly the integer it holds.
// Lock freedom alone does not promise that.
static_assert(sizeof(std::atomic<std::uint64_t>) == 8 && alignof(std::atomic<std::uint64_t>) == 8,
              "An atomic slot word must have the size and alignment of uint64_t");
static_assert(offsetof(InputEventRingShm, header) == 0, "The standard block header must come first");
static_assert(offsetof(InputEventRingShm, record_size) == 12, "record_size offset is pinned");
static_assert(offsetof(InputEventRingShm, capacity) == 16, "capacity offset is pinned");
static_assert(offsetof(InputEventRingShm, write_seq) == 64, "write_seq must own its own cache line");

/** Block size in bytes for a ring of `capacity` slots of `record_size` bytes. */
constexpr std::uint64_t inputEventRingBlockSize(std::uint32_t capacity,
                                                std::uint32_t record_size = k_input_event_size) {
    return static_cast<std::uint64_t>(k_input_event_ring_slot_offset) +
           static_cast<std::uint64_t>(capacity) * static_cast<std::uint64_t>(record_size);
}

/** Validated read-only view of a ring. capacity and record_size are latched at open time and are
 *  never read again: the ring header can change during the session. */
struct InputEventRingReadView {
    const std::atomic<std::uint64_t>* write_seq   = nullptr;
    const std::uint8_t*               slot_area   = nullptr;
    std::uint32_t                     capacity    = 0;
    std::uint32_t                     mask        = 0;
    std::uint32_t                     record_size = 0;

    bool isValid() const { return write_seq != nullptr; }
};

/** Result of one read call. */
struct InputEventReadResult {
    /** Events written to the caller array, oldest first. */
    std::uint32_t count = 0;

    /** Events skipped before those. They are never delivered. Saturates at UINT32_MAX, so the exact
     *  value is for diagnostics only. */
    std::uint32_t lost  = 0;
};

namespace detail {

/** Ring parameters that survived validation. */
struct InputEventRingLayout {
    std::uint32_t capacity    = 0;
    std::uint32_t record_size = 0;
    bool          valid       = false;
};

/** Ring parameters that this build accepts, whatever wrote them. */
constexpr bool inputEventRingParamsValid(std::uint32_t capacity, std::uint32_t record_size) {
    return capacity >= k_input_event_ring_min_capacity && capacity <= k_input_event_ring_max_capacity &&
           (capacity & (capacity - 1u)) == 0u && record_size >= k_input_event_min_record_size &&
           record_size <= k_input_event_max_record_size && (record_size % k_input_event_record_granularity) == 0u;
}

/** Address of a slot as an array of atomic words. Shared memory holds no C++ objects across
 *  processes, so the words are reached by offset. The stride is a multiple of 32 and the slot area
 *  starts at 128, so every slot base is 8-byte aligned. */
inline const std::atomic<std::uint64_t>* inputEventRingSlot(const std::uint8_t* slot_area, std::uint32_t index,
                                                            std::uint32_t record_size) {
    return reinterpret_cast<const std::atomic<std::uint64_t>*>(slot_area +
                                                               static_cast<std::size_t>(index) * record_size);
}

/** True if the block starts on a cache line. A shared memory mapping is page aligned, so only a
 *  synthetic buffer can fail this. */
inline bool inputEventRingBufferAligned(const void* buffer) {
    return (reinterpret_cast<std::uintptr_t>(buffer) % k_input_event_ring_cache_align) == 0u;
}

/** Check the block header before any slot is touched. */
inline InputEventRingLayout validateInputEventRing(const void* buffer, std::size_t buffer_size) {
    InputEventRingLayout layout;
    if (buffer == nullptr || !inputEventRingBufferAligned(buffer) || buffer_size < sizeof(InputEventRingShm)) {
        return layout;
    }

    const InputEventRingShm* ring = reinterpret_cast<const InputEventRingShm*>(buffer);

    // The backend bumps data_revision_counter to 2 once, after the parameters are in place. It is a
    // readiness flag here, not a seqlock: the ring has its own commit counter.
    if (ring->header.data_revision_counter < 2) {
        return layout;
    }

    // The readiness flag is published behind a release fence, so the parameters behind it are read
    // behind an acquire.
    std::atomic_thread_fence(std::memory_order_acquire);

    if (!SC_API_PROTOCOL_IS_SHM_VERSION_COMPATIBLE(SC_API_PROTOCOL_INPUT_EVENT_RING_SHM_VERSION,
                                                   ring->header.version)) {
        return layout;
    }

    // Another process writes the mapping, so each parameter is fetched once into a local copy and
    // the checks below run on the copy. A plain re-read of the field can return a value that the
    // checks never saw.
    std::uint32_t record_size;
    std::uint32_t capacity;
    std::uint32_t shm_size;
    std::memcpy(&record_size, &ring->record_size, sizeof(record_size));
    std::memcpy(&capacity, &ring->capacity, sizeof(capacity));
    std::memcpy(&shm_size, &ring->header.shm_size, sizeof(shm_size));

    if (!inputEventRingParamsValid(capacity, record_size)) {
        return layout;
    }

    // The two ceilings keep this product below 2^32, but the sum is still formed in uint64_t
    // so a hostile header cannot wrap it past the mapping bounds.
    const std::uint64_t needed = inputEventRingBlockSize(capacity, record_size);
    if (shm_size > buffer_size || needed > shm_size) {
        return layout;
    }

    layout.capacity    = capacity;
    layout.record_size = record_size;
    layout.valid       = true;
    return layout;
}

}  // namespace detail

/** Open a ring for reading. Returns an invalid view if the header does not pass the checks. */
inline InputEventRingReadView inputEventRingOpen(const void* buffer, std::size_t buffer_size) {
    InputEventRingReadView             view;
    const detail::InputEventRingLayout layout = detail::validateInputEventRing(buffer, buffer_size);
    if (!layout.valid) {
        return view;
    }

    const InputEventRingShm* ring = reinterpret_cast<const InputEventRingShm*>(buffer);

    view.write_seq                = &ring->write_seq;
    view.slot_area                = reinterpret_cast<const std::uint8_t*>(buffer) + k_input_event_ring_slot_offset;
    view.capacity                 = layout.capacity;
    view.mask                     = layout.capacity - 1u;
    view.record_size              = layout.record_size;
    return view;
}

/** Sequence number that the next committed event gets. A cursor set to this value delivers no
 *  history. The acquire also anchors a baseline that the caller reads after this call. */
inline std::uint64_t inputEventRingLiveEdge(const InputEventRingReadView& ring) {
    if (!ring.isValid()) {
        return 0;
    }
    return ring.write_seq->load(std::memory_order_acquire);
}

/** Copy up to `max_events` events into `out`, oldest first, and advance `cursor`. Never blocks.
 *  A call with `max_events` 0 still runs the overrun check and can move `cursor` to the live edge.
 *
 *  Every returned event is newer than every skipped event, so a skip found in the middle of a scan
 *  ends the call and the next call reports it.
 *
 *  The step order and the memory orders are the protocol. Do not change them:
 *
 *  - W1 is acquired first. It bounds the batch, and its acquire covers every event below it,
 *    including the words of the slot the reader is about to copy.
 *  - The window is strict. At a gap of exactly `capacity` the writer can already be inside the
 *    reader's slot, so the usable depth is capacity - 1.
 *  - copy, acquire fence, W2 cannot be reordered against each other. The fence pairs with the
 *    release fence of the writer and is what makes a torn copy visible.
 *  - W2 is relaxed and is never a bound of the batch. It only answers whether the writer passed the
 *    copied slot while the copy was running. */
inline InputEventReadResult inputEventRingRead(const InputEventRingReadView& ring, std::uint64_t& cursor,
                                               InputEvent* out, std::uint32_t max_events) {
    InputEventReadResult result;
    if (!ring.isValid() || (out == nullptr && max_events > 0)) {
        return result;
    }

    const std::uint64_t w1 = ring.write_seq->load(std::memory_order_acquire);
    if (cursor == w1) {
        return result;
    }

    if (w1 - cursor >= ring.capacity) {
        const std::uint64_t lost = w1 - cursor;
        result.lost              = lost > UINT32_MAX ? UINT32_MAX : static_cast<std::uint32_t>(lost);
        cursor                   = w1;
        return result;
    }

    // A stride narrower than the record leaves the tail of the copy zero, because zero is the absent
    // value of every field that the block does not carry.
    const std::uint32_t copy_words =
        (ring.record_size < k_input_event_size ? ring.record_size : k_input_event_size) / k_input_event_slot_word_size;

    while (result.count < max_events && cursor != w1) {
        const std::atomic<std::uint64_t>* slot = detail::inputEventRingSlot(
            ring.slot_area, static_cast<std::uint32_t>(cursor & ring.mask), ring.record_size);

        std::uint64_t words[k_input_event_word_count] = {};
        for (std::uint32_t i = 0; i < copy_words; ++i) {
            words[i] = slot[i].load(std::memory_order_relaxed);
        }

        std::atomic_thread_fence(std::memory_order_acquire);
        const std::uint64_t w2 = ring.write_seq->load(std::memory_order_relaxed);
        if (w2 - cursor >= ring.capacity) {
            // The writer reached this slot during the copy. Drop it and do not advance, so the overrun
            // check of the next call reports the loss.
            break;
        }

        std::memcpy(&out[result.count], words, sizeof(InputEvent));
        ++result.count;
        ++cursor;
    }

    return result;
}

}  // namespace sc_api

#endif  // SC_API_PROTOCOL_INPUT_EVENTS_H_
