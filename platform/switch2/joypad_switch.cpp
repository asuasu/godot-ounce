#include "joypad_switch.h"
#include "loading_screen.h"

struct ButtonMapping {
    u64 source;
    JoyButton target;
};

static const u64 pad_ids[JOYPADS_MAX] = {
    (1ULL << HidNpadIdType_No1) | (1ULL << HidNpadIdType_Handheld),
    1ULL << HidNpadIdType_No2,
    1ULL << HidNpadIdType_No3,
    1ULL << HidNpadIdType_No4,
};

static const ButtonMapping standard_buttons[] = {
    { HidNpadButton_A, JoyButton::B },
    { HidNpadButton_B, JoyButton::A },
    { HidNpadButton_X, JoyButton::Y },
    { HidNpadButton_Y, JoyButton::X },
    { HidNpadButton_L, JoyButton::LEFT_SHOULDER },
    { HidNpadButton_R, JoyButton::RIGHT_SHOULDER },
    { HidNpadButton_StickL, JoyButton::LEFT_STICK },
    { HidNpadButton_StickR, JoyButton::RIGHT_STICK },
    { HidNpadButton_Minus, JoyButton::BACK },
    { HidNpadButton_Plus, JoyButton::START },
    { HidNpadButton_Up, JoyButton::DPAD_UP },
    { HidNpadButton_Down, JoyButton::DPAD_DOWN },
    { HidNpadButton_Left, JoyButton::DPAD_LEFT },
    { HidNpadButton_Right, JoyButton::DPAD_RIGHT },
};

static void send_buttons(Input *input, int device, u64 pressed, u64 released) {
    for (const ButtonMapping &mapping : standard_buttons) {
        if (pressed & mapping.source)
            input->joy_button(device, mapping.target, true);
        if (released & mapping.source)
            input->joy_button(device, mapping.target, false);
    }
}

JoypadSwitch::JoypadSwitch(Input *p_input) :
        input(p_input) {
    padConfigureInput(JOYPADS_MAX, HidNpadStyleSet_NpadStandard);
    for (int i = 0; i < JOYPADS_MAX; i++)
        padInitializeWithMask(&pads[i], pad_ids[i]);
}

void JoypadSwitch::process() {
    if (!loading_is_common_complete())
        return;
    connected_count = 0;
    for (int index = 0; index < JOYPADS_MAX; index++) {
        padUpdate(&pads[index]);
        if (padIsConnected(&pads[index]))
            connected_count++;
    }

    for (int index = 0; index < JOYPADS_MAX; index++) {
        const bool connected = padIsConnected(&pads[index]);
        if (connected != connected_pads[index]) {
            connected_pads[index] = connected;
            input->joy_connection_changed(index, connected, "Nintendo Switch Controller", "switch2");
        }

        const HidAnalogStickState left = padGetStickPos(&pads[index], 0);
        input->joy_axis(index, JoyAxis::LEFT_X, left.x / 32767.0f);
        input->joy_axis(index, JoyAxis::LEFT_Y, -left.y / 32767.0f);
        const HidAnalogStickState right = padGetStickPos(&pads[index], 1);
        input->joy_axis(index, JoyAxis::RIGHT_X, right.x / 32767.0f);
        input->joy_axis(index, JoyAxis::RIGHT_Y, -right.y / 32767.0f);

        const u64 held = padGetButtons(&pads[index]);
        input->joy_axis(index, JoyAxis::TRIGGER_LEFT, (held & HidNpadButton_ZL) ? 1.0f : 0.0f);
        input->joy_axis(index, JoyAxis::TRIGGER_RIGHT, (held & HidNpadButton_ZR) ? 1.0f : 0.0f);
        send_buttons(input, index, padGetButtonsDown(&pads[index]), padGetButtonsUp(&pads[index]));
    }
}
