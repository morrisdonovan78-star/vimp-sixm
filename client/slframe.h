// slframe.h: what the game's picture was made from, as the game's layer tells it to NVIDIA's Streamline for upscaling and frame
// generation: how far away each place of the picture is (its depth) and the camera. We look at what goes through there and
// change nothing. Without Streamline (other cards) there is nothing to see here and take() gives an empty one.
#pragma once
#include <cstdint>

struct ID3D12Resource;

namespace slframe {
struct Given {
    ID3D12Resource* depth = nullptr;
    uint32_t state = 0;                       // the state the depth is in (D3D12_RESOURCE_STATES)
    uint32_t left = 0, top = 0, width = 0, height = 0;  // the part of it that is used; 0: all
    uint32_t frame = 0;                       // the number of the frame
    bool hasCam = false;                      // the camera of that very frame:
    float jitter[2] = {};                     // how far that frame was moved for the upscaler, in the depth's own dots
    float toClip[16] = {}, pos[3] = {}, up[3] = {}, right[3] = {}, ahead[3] = {};
};
void hook();        // once Streamline is there; cheap to call again
Given take();       // the newest that was given
}  // namespace slframe
