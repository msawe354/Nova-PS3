#pragma once
#include <array>
#include <cstdint>
#include "scheduler/guest/GuestThread.hpp"
#include "rsx/shaders/vertex/VertexProgram.hpp"
#include "rsx/TextureData.hpp"
#include <optional>
#include <vector>
namespace nova::rsx {
struct DrawShaderMemo;
struct Context {
    static constexpr uint32_t local=0xc0000000,bytes=249u<<20;
    uint32_t base{},io{},size{},backing{};
    uint32_t control() const {return base+0x100;}
    uint32_t labels() const {return base+0x1000;}
    uint32_t to_io() const {return base+0x2000;}
    uint32_t to_ea() const {return base+0x4000;}
    struct Display {uint32_t offset{},pitch{},width{},height{};};
    std::array<Display,8> buffers{};
    struct Tile {
        uint32_t location,offset,size,pitch,compression,tag,bank;
        bool bound;
    };
    struct Zcull {
        uint32_t offset,width,height,start,format,samples,direction,cull_format;
        uint32_t stencil_func,stencil_ref,stencil_mask;
    };
    std::array<std::optional<Tile>,15> tiles{};
    std::array<std::optional<Zcull>,8> zcull{};
    const Tile* tile_at(uint32_t location,uint32_t offset) const {
        for(auto& t:tiles)
            if(t && t->bound && t->location==location && offset>=t->offset && offset-t->offset<t->size)
                return &*t;
        return nullptr;
    }
    uint32_t flip_mode=2,front=UINT32_MAX,flip_handler{},vblank_handler{},queue_handler{};
    uint32_t pending=UINT32_MAX;
    bool flip_waiting=true; // reset by the PPU, completed by scanout (not submission)
    uint32_t user_handler{};
    std::optional<uint32_t> user_event;
    std::vector<uint8_t> scanout;
    std::array<uint32_t,2048> registers{};
    VertexProgram vertex;
    std::shared_ptr<const DrawShaderMemo> shader_memo;
    uint64_t shader_translations{},shader_cache_hits{},vertex_translations{},fragment_translations{};
    // At most two bounded, exactly revalidated source textures per draw context.
    static constexpr unsigned max_draw_textures=2;
    std::array<std::optional<TextureMemo>,max_draw_textures> texture_memos;
    TextureWork texture_work;
    uint64_t command_setups{}; // One command pool + primary buffer + completion fence.
    // The synthetic benchmark can disable either optimization independently.
    bool texture_reuse=true,texture_partial=true;
    using InlineVertex=std::array<std::array<float,4>,16>;
    std::vector<uint32_t> inline_words;
    // One primitive spans every FIFO packet between BEGIN and END.
    std::vector<uint32_t> vertex_indices;
    // Positions, not index values: DRAW_ARRAYS is never restarted and guest
    // packets can change the enabled flag or sentinel during the stream.
    std::vector<uint32_t> restart_positions;
    std::vector<InlineVertex> inline_vertices;
    bool has_draw{},draw_since_flip{};
    struct ImageTransfer {
        uint32_t dma{},format{},pitch{},offset{},point{},output{},input{},cursor{};
        uint32_t source_format=4,operation=3;
    } transfer;
    // Subchannel 6 source and operation. The destination surface is shared
    // with the subchannel 5 inline image engine through subchannel 3.
    struct ScaledImage {
        uint32_t dma{},surface{},conversion{},format{},operation{},clip_point{},clip_size{};
        uint32_t out_point{},out_size{},step_x{},step_y{},input_size{},input_format{},offset{};
    } scaled;
    std::optional<uint32_t> fifo_return;
    bool flip_event{},queue_event{};
    uint64_t next_vblank{};
    std::optional<ThreadState> interrupted;
};
// Linear, single-sampled local Z24S8. Guest words have depth in the
// high 24 bits; the stencil byte is preserved by depth-only operations.
struct DepthSurface {
    uint32_t offset,pitch;
};
DepthSurface depth_surface(const Context&,unsigned right,unsigned bottom);
constexpr uint32_t callback_return=0xfffffff0;
uint32_t enqueue_flip(Ppu&);
void enqueue_wait_flip(Ppu&);
void image_transfer(Ppu&,Context&,uint32_t method,uint32_t value);
void decode_inline(Context&);
void append_vertex_batch(Ppu&,Context&,uint32_t method,uint32_t argument);
std::array<float,4> vertex_attribute(Ppu&,const Context&,unsigned slot,uint32_t index);
void surface_method(Ppu&,Context&,uint32_t method,uint32_t value);
void service_display(Ppu&,uint64_t now);
}
