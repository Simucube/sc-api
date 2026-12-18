#include <sc-api/api.h>
#include <sc-api/device_info.h>
#include <sc-api/events.h>
#include <sc-api/ffb.h>
#include <sc-api/sim_data.h>
#include <sc-api/telemetry.h>
#include <sc-api/time.h>

#include <cassert>
#include <cstddef>
#include <iostream>
#include <string>
#include <vector>

/** Prints a control, its inputs and its child controls. A composite control, such as a funky switch, is the parent
 *  of its parts. */
void printControl(const sc_api::device_info::DeviceInfo& device, const sc_api::device_info::Control& control,
                  const std::string& indent) {
    std::cout << indent << control.id << " type: " << toString(control.type) << "\n";
    for (const auto& input : device.getInputs()) {
        if (input.control != control.id) continue;

        std::cout << indent << "\tinput " << input.id;
        // Only an input of a directional control, such as a D-pad, has a direction
        if (input.direction) {
            std::cout << " direction: " << sc_api::device_info::toString(*input.direction);
        }
        std::cout << "\n";
    }
    for (const auto& child : device.getControls()) {
        if (child.parent_id == control.id) {
            printControl(device, child, indent + '\t');
        }
    }
}

void printDeviceInfo(const std::shared_ptr<sc_api::device_info::FullInfo> info) {
    std::cout << "Connected devices:\n";
    for (const sc_api::device_info::DeviceInfo& device : *info) {
        std::cout << "UID: " << device.getUid() << " Session id: " << device.getSessionId().id
                  << " role: " << toString(device.getRole()) << std::endl;
        std::cout << "\tManufacturer id: " << device.getManufacturerId() << '\n';
        std::cout << "\tProduct id: " << device.getProductId() << '\n';

        if (device.getParentSessionId()) {
            std::cout << "\tParent: " << info->getBySessionId(device.getParentSessionId())->getUid() << "\n";
        }

        if (!device.getControls().empty()) {
            std::cout << "\tControls:\n";
            for (const auto& control : device.getControls()) {
                if (control.parent_id.empty()) {
                    printControl(device, control, "\t\t");
                }
            }
        }

        if (!device.getInputs().empty()) {
            std::cout << "\tInputs:\n";
            for (const auto& input : device.getInputs()) {
                std::cout << "\t\t" << input.id << " type: " << toString(input.type);
                if (input.event_id) {
                    std::cout << " event_id: " << *input.event_id;
                }
                std::cout << "\n";
            }
        }

        const std::vector<sc_api::device_info::HidButtonInput> hid_buttons = device.getHidButtonInput();
        if (!hid_buttons.empty()) {
            std::cout << "\tHID buttons:\n";
            for (std::size_t i = 0; i < hid_buttons.size(); ++i) {
                for (const auto& mapping : hid_buttons[i].mappings) {
                    std::cout << "\t\t" << i << " <- device " << mapping.device_id.id << " input " << mapping.input_id
                              << "\n";
                }
            }
        }

        const std::vector<sc_api::device_info::HidHatInput> hid_hats = device.getHidHatInput();
        if (!hid_hats.empty()) {
            std::cout << "\tHID hats:\n";
        }
        for (std::size_t hat = 0; hat < hid_hats.size(); ++hat) {
            const bool eight_way = hid_hats[hat].mode == sc_api::device_info::HatMode::eight_way;
            std::cout << "\t\tHID hat " << hat + 1 << (eight_way ? " (8-way)\n" : " (4-way)\n");
            for (std::size_t direction = 0; direction < hid_hats[hat].directions.size(); ++direction) {
                const auto hat_direction = static_cast<sc_api::device_info::HatDirection>(direction);
                for (const auto& mapping : hid_hats[hat].directions[direction].mappings) {
                    std::cout << "\t\t\t" << sc_api::device_info::toString(hat_direction) << " <- device "
                              << mapping.device_id.id << " input " << mapping.input_id << "\n";
                }
            }
        }

        if (!device.getFeedbacks().empty()) {
            std::cout << "\tFeedback types:\n";
            for (const auto& ffb : device.getFeedbacks()) {
                std::cout << "\t\t" << ffb.id << " type: " << toString(ffb.type) << "\n";
            }
        }

        std::cout << std::endl;
    }
}

int main(int argc, char* argv[]) {
    sc_api::Api                              api;
    std::unique_ptr<sc_api::Api::EventQueue> event_queue = api.createEventQueue();

    static constexpr float force_output_N                = 5;
    while (true) {
        auto event = event_queue->pop();
        if (auto* s = sc_api::event::getIfDeviceInfoChanged(&event)) {
            std::cout << "Device info changed\n\n";

            if (s->session) {
                auto device_info = s->session->getDeviceInfo();
                if (device_info) {
                    printDeviceInfo(device_info);
                }
            }
        }
    }
}
