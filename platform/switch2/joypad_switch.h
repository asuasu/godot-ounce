#pragma once

#include "core/input/input.h"
#include "switch_wrapper.h"

#define JOYPADS_MAX 4

class JoypadSwitch {
    Input *input;
    PadState pads[JOYPADS_MAX];
    bool connected_pads[JOYPADS_MAX] = {};
    int connected_count = 0;

public:
    JoypadSwitch(Input *p_input);
    void process();
    int get_controller_count() const { return connected_count; }
};
