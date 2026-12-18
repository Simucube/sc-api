"""Print connected device info whenever it changes."""

import simucube_api


def print_control(device, control, indent):
    """Print a control, its inputs and its child controls. A funky switch is the parent of its parts."""
    print(f"{indent}Control: {control.id} type={control.type.name}")
    for device_input in device.inputs:
        if device_input.control != control.id:
            continue
        # Only an input of a directional control, such as a D-pad, has a direction
        direction = f" direction={device_input.direction.name}" if device_input.direction is not None else ""
        print(f"{indent}  Input: {device_input.id} type={device_input.type.name}{direction}")
    for child in device.controls:
        if child.parent_id == control.id:
            print_control(device, child, indent + "  ")


with simucube_api.Api() as api:
    for event in api.events():
        match event:
            case simucube_api.DeviceInfoChanged(session=session):
                full_info = session.device_info
                if full_info is None:
                    continue
                print("Connected devices:")
                for device in full_info:
                    print(
                        f"  UID: {device.uid}  Session ID: {device.session_id}"
                        f"  Role: {device.role}"
                    )
                    print(f"    Manufacturer: {device.manufacturer_id}")
                    print(f"    Product: {device.product_id}")
                    if device.parent_session_id:
                        parent = full_info.get_by_session_id(device.parent_session_id)
                        if parent:
                            print(f"    Parent: {parent.uid}")
                    for fb in device.feedbacks:
                        print(f"    Feedback: {fb.id} type={fb.type}")
                    for control in device.controls:
                        if not control.parent_id:
                            print_control(device, control, "    ")
                    for hat_index, hat in enumerate(device.hid_hats):
                        print(f"    HID hat {hat_index + 1} ({hat.mode.name})")
                        # directions holds all eight; a direction the mode does not report has no mappings
                        for direction, hid_input in zip(simucube_api.HatDirection, hat.directions, strict=True):
                            for mapping in hid_input.mappings:
                                print(f"      {direction.name} <- device {mapping.device_id.id} input {mapping.input_id}")
                print()
