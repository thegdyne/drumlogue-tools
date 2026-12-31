/* Snap: what the drumlogue shows for this unit. The order is the order of the MIDI controls: CC 16 is TYPE. */
#include "unit.h"

#define EMPTY {0, 0, 0, 0, k_unit_param_type_none, 0, 0, 0, {""}}

const __unit_header unit_header_t unit_header = {
    .header_size = sizeof(unit_header_t),
    .target = UNIT_TARGET_PLATFORM | k_unit_module_synth,
    .api = UNIT_API_VERSION,
    .dev_id = 0x52554D49U, /* "RUMI" */
    .unit_id = 1U,
    .version = 0x00000100U, /* 0.1.0 */
    .name = "Snap",
    .num_presets = 0,
    .num_params = 6,
    .params = {
        /* min, max, center, default */
        {0, 3, 0, 0, k_unit_param_type_strings, 0, 0, 0, {"TYPE"}},
        {0, 100, 0, 25, k_unit_param_type_percent, 0, 0, 0, {"LENGTH"}},
        {0, 100, 0, 50, k_unit_param_type_percent, 0, 0, 0, {"TONE"}},
        {-24, 24, 0, 0, k_unit_param_type_semi, 0, 0, 0, {"PITCH"}},

        {0, 100, 0, 0, k_unit_param_type_percent, 0, 0, 0, {"DRIVE"}},
        {0, 100, 0, 70, k_unit_param_type_percent, 0, 0, 0, {"LEVEL"}},
        EMPTY, EMPTY,
        EMPTY, EMPTY, EMPTY, EMPTY,
        EMPTY, EMPTY, EMPTY, EMPTY,
        EMPTY, EMPTY, EMPTY, EMPTY,
        EMPTY, EMPTY, EMPTY, EMPTY}};
