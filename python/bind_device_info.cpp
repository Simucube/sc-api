#include <nanobind/make_iterator.h>
#include <nanobind/nanobind.h>
#include <nanobind/stl/function.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/shared_ptr.h>
#include <nanobind/stl/string.h>
#include <sc-api/device_info.h>

#include <cstddef>
#include <optional>
#include <string>

#include "bind_util.h"

namespace nb = nanobind;

using sc_api::DeviceSessionId;
using sc_api::device_info::Control;
using sc_api::device_info::DashPixelFormat;
using sc_api::device_info::DeviceInfo;
using sc_api::device_info::DeviceInfoPtr;
using sc_api::device_info::Feedback;
using sc_api::device_info::FullInfo;
using sc_api::device_info::HatDirection;
using sc_api::device_info::HatMode;
using sc_api::device_info::HidAxisInput;
using sc_api::device_info::HidButtonInput;
using sc_api::device_info::HidHatInput;
using sc_api::device_info::Input;
using sc_api::device_info::InputMapping;
using sc_api::device_info::RgbLightFeedback;
using sc_api::device_info::ScreenFeedback;
using sc_api::device_info::UsbDeviceInfo;
using sc_api::device_info::VariableRef;

// See the note on DeviceInfo::weak_from_this. Losing the detection gives a shared_ptr from Python a
// second control block over a device that FullInfo owns.
static_assert(bind_util::has_shared_from_this_v<DeviceInfo>, "DeviceInfo must keep weak_from_this() public");
static_assert(bind_util::has_shared_from_this_v<const DeviceInfo>,
              "DeviceInfo must keep the const weak_from_this() public");
static_assert(bind_util::has_shared_from_this_v<FullInfo>,
              "FullInfo must inherit std::enable_shared_from_this publicly");

namespace {

/// Hand copies of BSON-backed structs to Python so that each one keeps `owner` alive.
///
/// Control, Input, Feedback, the typed feedback views and the reference structs hold
/// std::string_view and raw BSON pointers into the buffer that FullInfo owns. nanobind copies
/// each of them into an independent Python object, so without this the views outlive the buffer
/// as soon as the last reference to the owning DeviceInfo is dropped. The reference goes on every
/// element, not on the list, because an element can be kept after the list itself is gone.
template <typename Container>
nb::typed<nb::list, typename Container::value_type> castViews(const Container& items, nb::handle owner) {
    nb::list result;
    for (const auto& item : items) {
        nb::object obj = nb::cast(item);
        bind_util::keepAlive(obj, owner);
        result.append(obj);
    }
    return result;
}

}  // namespace

void bind_device_info(nb::module_& m) {
    // --- VariableRef ---

    nb::class_<VariableRef>(m, "VariableRef", "Reference to a variable on a specific device.")
        .def_prop_ro(
            "device_session_id", [](const VariableRef& self) { return self.device_session_id; },
            "Session ID of the device that owns this variable.")
        .def_prop_ro(
            "id", [](const VariableRef& self) { return std::string(self.id); }, "Variable identifier string.")
        .def("__repr__", [](const VariableRef& self) {
            return "<VariableRef device=" + std::to_string(self.device_session_id.id) + " id='" + std::string(self.id) +
                   "'>";
        });

    // --- InputMapping ---

    nb::class_<InputMapping>(m, "InputMapping", "Maps an input channel to a specific device.")
        .def_prop_ro(
            "device_id", [](const InputMapping& self) { return self.device_id; },
            "Session ID of the device this input is mapped to.")
        .def_prop_ro(
            "input_id", [](const InputMapping& self) { return std::string(self.input_id); },
            "Identifier of the input on the target device.")
        .def("__repr__", [](const InputMapping& self) {
            return "<InputMapping device=" + std::to_string(self.device_id.id) + " input='" +
                   std::string(self.input_id) + "'>";
        });

    // --- Control ---

    nb::class_<Control>(m, "Control", "A physical control on a device, such as a pedal, button, or wheel.")
        .def_prop_ro(
            "id", [](const Control& self) { return std::string(self.id); }, "Unique identifier for this control.")
        .def_prop_ro(
            "parent_id", [](const Control& self) { return std::string(self.parent_id); },
            "Identifier of the parent control, or an empty string if this is a top-level control.")
        .def_prop_ro(
            "name", [](const Control& self) { return std::string(self.name); }, "Human-readable name of this control.")
        .def_prop_ro(
            "type", [](const Control& self) { return self.type; }, "Type classification of this control.")
        .def("__repr__", [](const Control& self) {
            return "<Control id='" + std::string(self.id) + "' name='" + std::string(self.name) + "'>";
        });

    // --- Input ---

    nb::enum_<HatDirection>(m, "HatDirection",
                            "Direction of a directional control or of a HID hat switch, in compass order.")
        .value("up", HatDirection::up)
        .value("up_right", HatDirection::up_right)
        .value("right", HatDirection::right)
        .value("down_right", HatDirection::down_right)
        .value("down", HatDirection::down)
        .value("down_left", HatDirection::down_left)
        .value("left", HatDirection::left)
        .value("up_left", HatDirection::up_left);

    nb::class_<Input>(m, "Input", "An input channel of a control, representing one measurable signal.")
        .def_prop_ro(
            "id", [](const Input& self) { return std::string(self.id); }, "Unique identifier for this input.")
        .def_prop_ro(
            "control", [](const Input& self) { return std::string(self.control); },
            "Identifier of the parent control that owns this input.")
        .def_prop_ro(
            "type", [](const Input& self) { return self.type; }, "Type classification of this input.")
        .def_prop_ro(
            "role", [](const Input& self) { return self.role; },
            "Functional role of this input (e.g. throttle, brake).")
        .def_prop_ro(
            "variable", [](const Input& self) { return self.variable; }, nb::keep_alive<0, 1>(),
            "Reference to the variable that carries this input's real-time value.")
        .def_prop_ro(
            "range_begin", [](const Input& self) { return self.range_begin; },
            "Start of the raw value range reported by this input.")
        .def_prop_ro(
            "range_end", [](const Input& self) { return self.range_end; },
            "End of the raw value range reported by this input.")
        .def_prop_ro(
            "event_id", [](const Input& self) { return self.event_id; },
            "Id of this input in the input event stream (``InputEvent.input_id`` of a button event), or None if the "
            "stream does not report it. The value is the source id of the input: the number that the device sends "
            "for it, before the user's mapping to a HID input. ``decode_source_id`` reads it. The state of the input "
            "is the bit variable that ``variable`` names.")
        .def_prop_ro(
            "direction", [](const Input& self) { return self.direction; },
            "``HatDirection`` that this input is on its control. Set only for an input of a directional control "
            "(``ControlType.dir_4way``, ``dir_2way`` or ``hat_switch``), else ``None``. The input is a button like "
            "any other. The direction describes the control and tells nothing about the HID input that the input is "
            "mapped to: ``InputEvent.hid_index`` and ``DeviceInfo.hid_hats`` tell that.")
        .def("__repr__", [](const Input& self) { return "<Input id='" + std::string(self.id) + "'>"; });

    // --- Feedback ---

    nb::class_<Feedback>(m, "Feedback", "An output or feedback channel on a control.")
        .def_prop_ro(
            "id", [](const Feedback& self) { return std::string(self.id); }, "Unique identifier for this feedback.")
        .def_prop_ro(
            "control", [](const Feedback& self) { return std::string(self.control); },
            "Identifier of the parent control that owns this feedback.")
        .def_prop_ro(
            "type", [](const Feedback& self) { return self.type; }, "Type classification of this feedback.")
        .def("__repr__", [](const Feedback& self) { return "<Feedback id='" + std::string(self.id) + "'>"; });

    // --- RgbLightFeedback ---

    nb::class_<RgbLightFeedback>(m, "RgbLightFeedback", "Specialized feedback descriptor for an RGB LED on a device.")
        .def_prop_ro(
            "id", [](const RgbLightFeedback& self) { return std::string(self.id); },
            "Unique identifier for this RGB light feedback.")
        .def_prop_ro(
            "control", [](const RgbLightFeedback& self) { return std::string(self.control); },
            "Identifier of the parent control that owns this RGB light.")
        .def_prop_ro(
            "index", [](const RgbLightFeedback& self) { return self.index; },
            "Zero-based index of this LED among all RGB lights on the device.")
        .def_prop_ro(
            "is_valid", [](const RgbLightFeedback& self) { return self.isValid(); },
            "True if this object was successfully constructed from a compatible Feedback.")
        .def_static("from_feedback", &RgbLightFeedback::fromFeedback, nb::arg("feedback"), nb::keep_alive<0, 1>(),
                    "Construct an RgbLightFeedback from a generic Feedback.\n\n"
                    "Always check ``is_valid`` on the returned object; it will be False if\n"
                    "the given feedback is not an RGB light feedback.")
        .def("__repr__", [](const RgbLightFeedback& self) {
            return "<RgbLightFeedback id='" + std::string(self.id) + "' index=" + std::to_string(self.index) + ">";
        });

    // --- DashPixelFormat ---

    nb::enum_<DashPixelFormat>(m, "DashPixelFormat", "Pixel format of a streamable device screen.")
        .value("rgb565", DashPixelFormat::rgb565, "16-bit RGB (5-6-5 layout), 2 bytes per pixel.");

    // --- ScreenFeedback ---

    nb::class_<ScreenFeedback>(m, "ScreenFeedback",
                               "Describes a streamable screen on a device.\n\n"
                               "The object is invalid (``is_valid`` False) when the width or height is\n"
                               "missing, malformed or 0. ``width`` and ``height`` give the frame size that\n"
                               "``DashStreamer.stream_frame`` expects. ``max_mouse_suppressed_areas`` can rise\n"
                               "after the device appears: re-read it on a device info change, or pass the areas\n"
                               "anyway and the device applies what it takes.")
        .def_prop_ro(
            "id", [](const ScreenFeedback& self) { return std::string(self.id); },
            "Unique identifier for this screen feedback.")
        .def_prop_ro(
            "control", [](const ScreenFeedback& self) { return std::string(self.control); },
            "Identifier of the parent control that owns this screen.")
        .def_prop_ro(
            "width", [](const ScreenFeedback& self) { return self.width; }, "Screen width in pixels.")
        .def_prop_ro(
            "height", [](const ScreenFeedback& self) { return self.height; }, "Screen height in pixels.")
        .def_prop_ro(
            "pixel_format", [](const ScreenFeedback& self) { return self.pixel_format; },
            "Pixel format that the screen expects.")
        .def_prop_ro(
            "max_mouse_suppressed_areas", [](const ScreenFeedback& self) { return self.max_mouse_suppressed_areas; },
            "Areas a streamed frame takes on this screen, at most MAX_MOUSE_SUPPRESSED_AREAS; 0 while unknown\n"
            "or unsupported.")
        .def_prop_ro(
            "is_valid", [](const ScreenFeedback& self) { return self.isValid(); },
            "True if this object was successfully constructed from a compatible Feedback.")
        .def_static("from_feedback", &ScreenFeedback::fromFeedback, nb::arg("feedback"), nb::keep_alive<0, 1>(),
                    "Construct a ScreenFeedback from a generic Feedback.\n\n"
                    "Always check ``is_valid`` on the returned object; it is False on a type mismatch,\n"
                    "or when the width or height is missing, malformed or 0.")
        .def("__repr__", [](const ScreenFeedback& self) {
            return "<ScreenFeedback id='" + std::string(self.id) + "' width=" + std::to_string(self.width) +
                   " height=" + std::to_string(self.height) + ">";
        });

    // --- UsbDeviceInfo ---

    nb::class_<UsbDeviceInfo>(m, "UsbDeviceInfo", "USB HID information for a connected device.")
        .def_prop_ro(
            "hid_device_path", [](const UsbDeviceInfo& self) { return self.hid_device_path; },
            "System path to the HID device.")
        .def_prop_ro(
            "pid", [](const UsbDeviceInfo& self) { return self.pid; }, "USB product ID.")
        .def_prop_ro(
            "vid", [](const UsbDeviceInfo& self) { return self.vid; }, "USB vendor ID.")
        .def("__repr__", [](const UsbDeviceInfo& self) {
            return "<UsbDeviceInfo pid=" + std::to_string(self.pid) + " vid=" + std::to_string(self.vid) + ">";
        });

    // --- HidAxisInput ---

    nb::class_<HidAxisInput>(m, "HidAxisInput", "HID axis mapping information for one axis exposed by the device.")
        .def_prop_ro(
            "role", [](const HidAxisInput& self) { return self.role; }, "Functional role of this HID axis.")
        .def_prop_ro(
            "range_low", [](const HidAxisInput& self) { return self.range_low; }, "Minimum raw HID value of this axis.")
        .def_prop_ro(
            "range_high", [](const HidAxisInput& self) { return self.range_high; },
            "Maximum raw HID value of this axis.")
        .def_prop_ro(
            "mappings", [](nb::handle self) { return castViews(nb::cast<const HidAxisInput&>(self).mappings, self); },
            "List of InputMapping entries that feed into this HID axis.")
        .def("__repr__", [](const HidAxisInput& self) {
            return "<HidAxisInput mappings=" + std::to_string(self.mappings.size()) + ">";
        });

    // --- HidButtonInput ---

    nb::class_<HidButtonInput>(m, "HidButtonInput",
                               "HID button mapping information for one button exposed by the device.")
        .def_prop_ro(
            "role", [](const HidButtonInput& self) { return self.role; }, "Functional role of this HID button.")
        .def_prop_ro(
            "mappings", [](nb::handle self) { return castViews(nb::cast<const HidButtonInput&>(self).mappings, self); },
            "List of InputMapping entries that feed into this HID button.")
        .def("__repr__", [](const HidButtonInput& self) {
            return "<HidButtonInput mappings=" + std::to_string(self.mappings.size()) + ">";
        });

    // --- HidHatInput ---

    nb::enum_<HatMode>(m, "HatMode", "Directions that a HID hat switch reports.")
        .value("four_way", HatMode::four_way, "up, right, down and left. HID values 0 to 3, in that order.")
        .value("eight_way", HatMode::eight_way, "All eight directions. The HID value is the HatDirection value.");

    nb::class_<HidHatInput>(m, "HidHatInput",
                            "HID hat switch mapping information for one hat exposed by the device.\n\n"
                            "In four_way mode exactly one active direction gives that direction. In eight_way mode "
                            "two adjacent active cardinal directions also give the diagonal between them. Any other "
                            "combination, such as opposite directions, reports centered.")
        .def_prop_ro(
            "mode", [](const HidHatInput& self) { return self.mode; }, "Directions that this hat reports.")
        .def_prop_ro(
            "directions",
            [](nb::handle self) { return castViews(nb::cast<const HidHatInput&>(self).directions, self); },
            "HidButtonInput of each of the eight directions, indexed by ``HatDirection.value``. A direction that "
            "``mode`` does not report has no mappings. A mapped input is any button of the device.")
        .def("__repr__", [](const HidHatInput& self) {
            return std::string(self.mode == HatMode::eight_way ? "<HidHatInput mode=eight_way>"
                                                               : "<HidHatInput mode=four_way>");
        });

    // --- DeviceInfo (held via shared_ptr<const DeviceInfo>) ---

    nb::class_<DeviceInfo>(m, "DeviceInfo", "Complete device information for one connected Simucube device.")
        .def_prop_ro(
            "uid", [](const DeviceInfo& self) { return std::string(self.getUid()); },
            "Persistent unique identifier; survives reconnects and session restarts.")
        .def_prop_ro(
            "session_id", [](const DeviceInfo& self) { return self.getSessionId(); },
            "Per-session device identifier; may change between sessions.")
        .def_prop_ro(
            "product_id", [](const DeviceInfo& self) { return std::string(self.getProductId()); },
            "Product identifier string.")
        .def_prop_ro(
            "product_name", [](const DeviceInfo& self) { return std::string(self.getProductName()); },
            "Human-readable product name.")
        .def_prop_ro(
            "manufacturer_id", [](const DeviceInfo& self) { return std::string(self.getManufacturerId()); },
            "Manufacturer identifier string.")
        .def_prop_ro(
            "manufacturer_name", [](const DeviceInfo& self) { return std::string(self.getManufacturerName()); },
            "Human-readable manufacturer name.")
        .def_prop_ro(
            "role", [](const DeviceInfo& self) { return self.getRole(); },
            "Role of this device in the device hierarchy (e.g. wheelbase, wheel, pedals).")
        .def_prop_ro(
            "parent_session_id",
            [](const DeviceInfo& self) -> nb::object {
                auto id = self.getParentSessionId();
                if (!id) return nb::none();
                return nb::cast(id);
            },
            "Session ID of the parent device, or ``None`` if this is a root device.")
        .def_prop_ro(
            "is_valid", [](const DeviceInfo& self) { return self.isValid(); },
            "True if this device info was successfully parsed and represents a live device.")
        .def_prop_ro(
            "controls",
            [](nb::handle self) { return castViews(nb::cast<const DeviceInfo&>(self).getControls(), self); },
            "List of all physical controls on this device.")
        .def_prop_ro(
            "inputs", [](nb::handle self) { return castViews(nb::cast<const DeviceInfo&>(self).getInputs(), self); },
            "List of all input channels on this device.")
        .def(
            "get_input_by_event_id",
            [](const DeviceInfo& self, uint16_t event_id) -> std::optional<Input> {
                const Input& input = self.getInputByEventId(event_id);
                if (!input) return std::nullopt;
                return input;
            },
            nb::arg("event_id"), nb::keep_alive<0, 1>(),
            "Return the input whose ``event_id`` equals ``event_id``, or ``None`` if this device has none.\n\n"
            ":param event_id: ``InputEvent.input_id`` of a button event of this device.")
        .def_prop_ro(
            "feedbacks",
            [](nb::handle self) { return castViews(nb::cast<const DeviceInfo&>(self).getFeedbacks(), self); },
            "List of all feedback/output channels on this device.")
        .def_prop_ro(
            "rgb_lights",
            [](nb::handle self) { return castViews(nb::cast<const DeviceInfo&>(self).getRgbLights(), self); },
            "List of RGB LED feedback descriptors on this device.")
        .def_prop_ro(
            "screens", [](nb::handle self) { return castViews(nb::cast<const DeviceInfo&>(self).getScreens(), self); },
            "List of streamable screen descriptors on this device. Only screens that parsed\n"
            "successfully are returned.")
        .def_prop_ro(
            "hid_axes",
            [](nb::handle self) { return castViews(nb::cast<const DeviceInfo&>(self).getHidAxisInput(), self); },
            "List of HID axis mappings exposed by this device.")
        .def_prop_ro(
            "hid_buttons",
            [](nb::handle self) { return castViews(nb::cast<const DeviceInfo&>(self).getHidButtonInput(), self); },
            "List of HID button mappings exposed by this device.")
        .def_prop_ro(
            "hid_hats",
            [](nb::handle self) { return castViews(nb::cast<const DeviceInfo&>(self).getHidHatInput(), self); },
            "List of HID hat switch mappings exposed by this device, in report order. A HID hat has no index in "
            "``hid_buttons``.")
        .def_prop_ro(
            "usb_info", [](const DeviceInfo& self) { return self.getUsbInfo(); },
            "USB HID information for this device.")
        .def("__repr__", [](const DeviceInfo& self) {
            return "<DeviceInfo uid='" + std::string(self.getUid()) + "' product_name='" +
                   std::string(self.getProductName()) +
                   "' role=" + std::string(sc_api::device_info::toString(self.getRole())) + ">";
        });

    // --- FullInfoIterator (yields DeviceInfoPtr to avoid copying non-copyable DeviceInfo) ---

    struct FullInfoIterator {
        std::shared_ptr<FullInfo> info;
        std::size_t               index = 0;
        std::size_t               count = 0;

        DeviceInfoPtr next() {
            if (index >= count) throw nb::stop_iteration();
            return info->getByIndex(index++);
        }
    };

    nb::class_<FullInfoIterator>(m, "FullInfoIterator")
        .def(
            "__iter__", [](FullInfoIterator& self) -> FullInfoIterator& { return self; }, nb::rv_policy::none)
        .def("__next__", &FullInfoIterator::next);

    // --- FullInfo (held via shared_ptr<FullInfo>) ---

    nb::class_<FullInfo>(m, "FullInfo", "Snapshot of all connected devices, parsed from shared memory.")
        .def("__len__", &FullInfo::getDeviceCount)
        .def("__iter__",
             [](const std::shared_ptr<FullInfo>& self) { return FullInfoIterator{self, 0, self->getDeviceCount()}; })
        .def(
            "__getitem__",
            [](const std::shared_ptr<FullInfo>& self, int index) -> DeviceInfoPtr {
                int size = static_cast<int>(self->getDeviceCount());
                if (index < 0) index += size;
                if (index < 0 || index >= size) {
                    throw nb::index_error("FullInfo index out of range");
                }
                return self->getByIndex(static_cast<std::size_t>(index));
            },
            nb::arg("index"))
        .def(
            "get_by_uid",
            [](const std::shared_ptr<FullInfo>& self, const std::string& uid) -> nb::object {
                auto ptr = self->getByUid(uid);
                if (!ptr) return nb::none();
                return nb::cast(ptr);
            },
            nb::arg("uid"), "Return the DeviceInfo with the given persistent UID, or None if not found.")
        .def(
            "get_by_session_id",
            [](const std::shared_ptr<FullInfo>& self, DeviceSessionId id) -> nb::object {
                auto ptr = self->getBySessionId(id);
                if (!ptr) return nb::none();
                return nb::cast(ptr);
            },
            nb::arg("id"), "Return the DeviceInfo with the given session ID, or None if not found.")
        .def(
            "find_first",
            [](const std::shared_ptr<FullInfo>& self, const nb::callable& predicate) -> nb::object {
                for (std::size_t i = 0; i < self->getDeviceCount(); ++i) {
                    auto       ptr    = self->getByIndex(i);
                    nb::object py_dev = nb::cast(ptr);
                    if (nb::cast<bool>(predicate(py_dev))) {
                        return py_dev;
                    }
                }
                return nb::none();
            },
            nb::arg("predicate"), "Return the first DeviceInfo for which predicate returns True, or None if no match.")
        .def(
            "find_all",
            [](const std::shared_ptr<FullInfo>& self, const nb::callable& predicate) {
                nb::list result;
                for (std::size_t i = 0; i < self->getDeviceCount(); ++i) {
                    nb::object py_dev = nb::cast(self->getByIndex(i));
                    if (nb::cast<bool>(predicate(py_dev))) {
                        result.append(py_dev);
                    }
                }
                return result;
            },
            nb::arg("predicate"), "Return a list of all DeviceInfo entries for which predicate returns True.")
        .def_prop_ro("revision", &FullInfo::getRevisionNumber,
                     "Monotonically increasing counter; increments each time the device list changes.")
        .def("__repr__", [](const FullInfo& self) {
            return "<FullInfo devices=" + std::to_string(self.getDeviceCount()) +
                   " revision=" + std::to_string(self.getRevisionNumber()) + ">";
        });
}
