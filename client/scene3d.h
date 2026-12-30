// scene3d.h: solid things of a resource's own, drawn into the game's picture with the camera of that very picture, so that
// they stand still in the world however fast one looks around. (A page is a picture over the game that comes a moment late.)
//
// A script gives meshes and pictures once, and then what stands where: scripts.cpp has SceneMesh, SceneTexture, SceneShow.
// nui_frame.cpp draws them at the game's Present, before the pages. They are drawn at four samples a pixel with a depth of
// their own; people and chairs of the game hide them through capsules the script names.
//
// The camera: the game's own viewport (found by LuzLink, plugin/viewport_proj.cpp and luzlink/viewport.h, Copyright (c) 2026
// acuteflower, MIT), kept once a frame. Build 1.0.2.1 only; on any other nothing is drawn and scene3d::works() is false.
#pragma once
#include <cstdint>
#include <string>

struct ID3D12Device;
struct ID3D12GraphicsCommandList;
struct ID3D12Resource;
struct IDXGISwapChain3;
namespace slframe { struct Given; }

namespace scene3d {
constexpr uint32_t kVertexBytes = 36;    // float3 place, float3 normal, float2 uv, 4 bytes colour (r, g, b, a)
constexpr uint32_t kThingBytes = 88;     // u32 mesh, u32 picture (0: white), 12 floats (three rows), 4 tint, 4 material
constexpr uint32_t kCapsuleBytes = 28;   // 7 floats: one end, the other end, how thick
constexpr uint32_t kLightBytes = 28;     // 7 floats: where, how far, colour
constexpr uint32_t kBlend = 0x80000000u; // in the mesh number: see-through, drawn after the solid ones in the order given

bool works();                                          // this build of the game has the camera we know
uint32_t mesh(const void* vertices, size_t bytes);     // 0: refused
uint32_t picture(const void* png, size_t bytes);       // 0: refused
bool show(const double origin[3], const void* things, size_t thingBytes, const void* capsules, size_t capsuleBytes,
          const void* lights, size_t lightBytes, const float ambient[6]);
void clear();                                          // nothing stands; meshes and pictures stay
void drop();                                           // everything goes (the resource stopped)
void behind(float frames);                             // how many frames the shown picture is behind the scripts
void onTick();                                         // once a frame of the game, on the scripts' thread: keeps its camera
void shown(IDXGISwapChain3* sc);                        // at every picture of the game's chain

// On the drawing thread. record: true when target() holds a picture to lay over the frame (premultiplied, w x h).
bool record(ID3D12Device* dev, ID3D12GraphicsCommandList* list, uint32_t w, uint32_t h, uint64_t fenceNow, uint64_t fenceDone);
// Before it, with the back buffer as the game left it (in PRESENT): finds out which camera the pictures have.
void watch(ID3D12GraphicsCommandList* list, ID3D12Resource* back, uint32_t w, uint32_t h, uint32_t format, uint64_t fenceNow, uint64_t fenceDone);
// What the layer told of the picture that is drawn into next (slframe.h): its own camera and depth. Empty: none.
void given(const slframe::Given& what);
ID3D12Resource* target();
void forget(bool release);                             // the device goes
}  // namespace scene3d
