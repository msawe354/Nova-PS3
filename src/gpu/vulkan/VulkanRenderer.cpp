#include "gpu/vulkan/VulkanRenderer.hpp"
#include "gpu/vulkan/ScanoutConversion.hpp"
#include "rsx/geometry/QuadElements.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <vulkan/vulkan_raii.hpp>
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <list>
#include <stdexcept>

namespace nova::rsx {
namespace {
namespace vr=vk::raii;
using Stage=vk::PipelineStageFlagBits;
using Access=vk::AccessFlagBits;
using Layout=vk::ImageLayout;
using Usage=vk::ImageUsageFlagBits;
constexpr auto pixel=vk::Format::eR8G8B8A8Unorm;
constexpr auto color=vk::ImageAspectFlagBits::eColor;
constexpr auto depth_format=vk::Format::eD24UnormS8Uint;
constexpr auto depth_aspect=vk::ImageAspectFlagBits::eDepth;
constexpr auto depth_stencil=depth_aspect|vk::ImageAspectFlagBits::eStencil;
constexpr auto depth_tests=Stage::eEarlyFragmentTests|Stage::eLateFragmentTests;
constexpr auto combined=vk::DescriptorType::eCombinedImageSampler;

struct Device {
    vr::Context context;
    vr::Instance instance{nullptr};
    vr::PhysicalDevice gpu{nullptr};
    vr::Device device{nullptr};
    vr::Queue queue{nullptr};
    vr::DescriptorSetLayout descriptors{nullptr};
    vr::PipelineLayout layout{nullptr};
    vr::RenderPass pass{nullptr},depth_pass{nullptr},stencil_pass{nullptr};
    vr::PipelineCache cache{nullptr};
    uint32_t family{};
    Device() {
        vk::ApplicationInfo app("NOVA",1,"NovaRSX",1,VK_API_VERSION_1_0);
        vk::InstanceCreateInfo instance_info({},&app);
#ifdef _WIN32
        std::array extensions{VK_KHR_SURFACE_EXTENSION_NAME,VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
        if(std::getenv("NOVA_WINDOW")) instance_info.setPEnabledExtensionNames(extensions);
#endif
        instance=vr::Instance(context,instance_info);
        vr::PhysicalDevices devices(instance);
        int rank=-1;
        for(auto& candidate:devices) {
            auto families=candidate.getQueueFamilyProperties();
            auto score=candidate.getProperties().deviceType==vk::PhysicalDeviceType::eDiscreteGpu?2:1;
            for(unsigned i=0;i<families.size();i++) {
                if(score>rank && (families[i].queueFlags&vk::QueueFlagBits::eGraphics)) {
                    gpu=candidate;family=i;rank=score;
                    break;
                }
            }
        }
        if(rank<0) throw std::runtime_error("No Vulkan graphics queue");
        float priority=1;
        vk::DeviceQueueCreateInfo q({},family,1,&priority);
        vk::DeviceCreateInfo device_info({},q);
#ifdef _WIN32
        const char* wsi=VK_KHR_SWAPCHAIN_EXTENSION_NAME;
        if(std::getenv("NOVA_WINDOW")) device_info.setPEnabledExtensionNames(wsi);
#endif
        device=vr::Device(gpu,device_info);
        queue=vr::Queue(device,family,0);
        std::array<vk::DescriptorSetLayoutBinding,Context::max_draw_textures> binding;
        for(unsigned slot=0;slot<binding.size();++slot)
            binding[slot]=vk::DescriptorSetLayoutBinding(slot,combined,1,vk::ShaderStageFlagBits::eFragment);
        descriptors=vr::DescriptorSetLayout(device,vk::DescriptorSetLayoutCreateInfo({},binding));
        const vk::PushConstantRange alpha(vk::ShaderStageFlagBits::eFragment,0,sizeof(float));
        layout=vr::PipelineLayout(device,vk::PipelineLayoutCreateInfo({},*descriptors,alpha));
        pass=make_pass(false,false);
        cache=vr::PipelineCache(device,vk::PipelineCacheCreateInfo{});
    }
    vr::RenderPass make_pass(bool depth,bool stencil) {
        auto attachment=[](vk::Format fmt,Layout layout) {
            return vk::AttachmentDescription({},fmt,vk::SampleCountFlagBits::e1,
                vk::AttachmentLoadOp::eLoad,vk::AttachmentStoreOp::eStore,
                vk::AttachmentLoadOp::eDontCare,vk::AttachmentStoreOp::eDontCare,layout,layout);
        };
        std::array attachments{attachment(pixel,Layout::eColorAttachmentOptimal),
                                     attachment(depth_format,Layout::eDepthStencilAttachmentOptimal)};
        if(stencil) attachments[1].setStencilLoadOp(vk::AttachmentLoadOp::eLoad)
                                  .setStencilStoreOp(vk::AttachmentStoreOp::eStore);
        vk::AttachmentReference color_ref(0,Layout::eColorAttachmentOptimal);
        vk::AttachmentReference depth_ref(1,Layout::eDepthStencilAttachmentOptimal);
        vk::SubpassDescription sub;
        sub.setPipelineBindPoint(vk::PipelineBindPoint::eGraphics).setColorAttachments(color_ref);
        if(depth) sub.setPDepthStencilAttachment(&depth_ref);
        vk::RenderPassCreateInfo info;
        info.setAttachmentCount(depth?2:1).setPAttachments(attachments.data()).setSubpasses(sub);
        return vr::RenderPass(device,info);
    }
    vr::RenderPass& render_pass(bool depth,bool stencil) {
        if(!depth) return pass;
        auto& selected=stencil?stencil_pass:depth_pass;
        if(!*selected) {
            const auto features=gpu.getFormatProperties(depth_format).optimalTilingFeatures;
            if(!(features&vk::FormatFeatureFlagBits::eDepthStencilAttachment))
                throw std::runtime_error("Vulkan device does not support Z24S8");
            selected=make_pass(true,stencil);
        }
        return selected;
    }
    vr::DeviceMemory allocate(vk::MemoryRequirements req,vk::MemoryPropertyFlags flags) {
        auto props=gpu.getMemoryProperties();
        for(unsigned i=0;i<props.memoryTypeCount;i++)
            if((req.memoryTypeBits&(1u<<i)) && (props.memoryTypes[i].propertyFlags&flags)==flags)
                return vr::DeviceMemory(device,vk::MemoryAllocateInfo(req.size,i));
        throw std::runtime_error("No suitable Vulkan memory type");
    }
};
Device& backend() {
    static thread_local Device d;
    return d;
}
#ifdef _WIN32
#include "Win32Swapchain.hpp"
#endif
struct Image {
    vr::DeviceMemory memory{nullptr};
    vr::Image image{nullptr};
    vr::ImageView view{nullptr};
    vk::Extent3D size;
    vk::ImageAspectFlags aspects;
    Image(Device& d,unsigned w,unsigned h,vk::ImageUsageFlags flags,vk::Format format=pixel,
          vk::ImageAspectFlags view_aspects=color):size(w,h,1),aspects(view_aspects) {
        image=vr::Image(d.device,vk::ImageCreateInfo({},vk::ImageType::e2D,format,size,
            1,1,vk::SampleCountFlagBits::e1,vk::ImageTiling::eOptimal,flags|Usage::eTransferDst));
        memory=d.allocate(image.getMemoryRequirements(),vk::MemoryPropertyFlagBits::eDeviceLocal);
        image.bindMemory(*memory,0);
        view=vr::ImageView(d.device,vk::ImageViewCreateInfo({},*image,vk::ImageViewType::e2D,
            format,{},vk::ImageSubresourceRange(aspects,0,1,0,1)));
    }
    vk::BufferImageCopy region(size_t pos) const {
        return {pos,0,0,vk::ImageSubresourceLayers(color,0,0,1),{},size};
    }
    void barrier(vr::CommandBuffer& cmd,Layout from,Layout to,vk::PipelineStageFlags src,vk::PipelineStageFlags dst,
                 vk::AccessFlags before,vk::AccessFlags after) {
        vk::ImageMemoryBarrier b(before,after,from,to,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,
                                 *image,vk::ImageSubresourceRange(aspects,0,1,0,1));
        cmd.pipelineBarrier(src,dst,{},{},{},b);
    }
    void upload(vr::CommandBuffer& cmd,vk::Buffer buffer,size_t pos) {
        barrier(cmd,Layout::eUndefined,Layout::eTransferDstOptimal,Stage::eTopOfPipe,Stage::eTransfer,
                {},Access::eTransferWrite);
        cmd.copyBufferToImage(buffer,*image,Layout::eTransferDstOptimal,region(pos));
    }
};
vk::BlendFactor factor(unsigned v) {
    switch(v&65535) {
    case 0:return vk::BlendFactor::eZero;
    case 1:return vk::BlendFactor::eOne;
    case 0x300:return vk::BlendFactor::eSrcColor;
    case 0x301:return vk::BlendFactor::eOneMinusSrcColor;
    case 0x302:return vk::BlendFactor::eSrcAlpha;
    case 0x303:return vk::BlendFactor::eOneMinusSrcAlpha;
    case 0x304:return vk::BlendFactor::eDstAlpha;
    case 0x305:return vk::BlendFactor::eOneMinusDstAlpha;
    case 0x306:return vk::BlendFactor::eDstColor;
    case 0x307:return vk::BlendFactor::eOneMinusDstColor;
    case 0x308:return vk::BlendFactor::eSrcAlphaSaturate;
    case 0x8001:return vk::BlendFactor::eConstantColor;
    case 0x8002:return vk::BlendFactor::eOneMinusConstantColor;
    case 0x8003:return vk::BlendFactor::eConstantAlpha;
    case 0x8004:return vk::BlendFactor::eOneMinusConstantAlpha;
    default:throw std::runtime_error("unsupported GCM blend factor");
    }
}
vk::BlendOp blend_op(uint16_t equation) {
    switch(equation) {
    case 0x8006:return vk::BlendOp::eAdd;
    case 0x8007:return vk::BlendOp::eMin;
    case 0x8008:return vk::BlendOp::eMax;
    case 0x800a:return vk::BlendOp::eSubtract;
    case 0x800b:return vk::BlendOp::eReverseSubtract;
    default:throw std::runtime_error("unsupported GCM blend equation");
    }
}
vk::SamplerAddressMode wrap(unsigned v) {
    switch(v) {
    case 1:return vk::SamplerAddressMode::eRepeat;
    case 2:return vk::SamplerAddressMode::eMirroredRepeat;
    case 3:return vk::SamplerAddressMode::eClampToEdge;
    default:throw std::runtime_error("unsupported GCM texture wrap");
    }
}
vk::Filter filter(unsigned v) {
    if(v==1) return vk::Filter::eNearest;
    if(v==2) return vk::Filter::eLinear;
    throw std::runtime_error("unsupported GCM texture filter");
}
vk::CompareOp comparison(uint32_t func) {
    constexpr std::array ops{vk::CompareOp::eNever,vk::CompareOp::eLess,vk::CompareOp::eEqual,
        vk::CompareOp::eLessOrEqual,vk::CompareOp::eGreater,vk::CompareOp::eNotEqual,
        vk::CompareOp::eGreaterOrEqual,vk::CompareOp::eAlways};
    if(func<0x200 || func>0x207) throw std::runtime_error("invalid GCM depth/stencil comparison");
    return ops[func-0x200];
}
vk::StencilOp stencil_op(uint32_t value) {
    switch(value) {
    case 0:return vk::StencilOp::eZero;
    case 0x150a:return vk::StencilOp::eInvert;
    case 0x1e00:return vk::StencilOp::eKeep;
    case 0x1e01:return vk::StencilOp::eReplace;
    case 0x1e02:return vk::StencilOp::eIncrementAndClamp;
    case 0x1e03:return vk::StencilOp::eDecrementAndClamp;
    case 0x8507:return vk::StencilOp::eIncrementAndWrap;
    case 0x8508:return vk::StencilOp::eDecrementAndWrap;
    default:throw std::runtime_error("unsupported GCM stencil operation");
    }
}
vk::PrimitiveTopology topology(unsigned v) {
    switch(v) {
    case 5:case 8:case 9:return vk::PrimitiveTopology::eTriangleList;
    case 6:return vk::PrimitiveTopology::eTriangleStrip;
    case 7:return vk::PrimitiveTopology::eTriangleFan;
    default:throw std::runtime_error("unsupported GCM primitive");
    }
}
// All draws wait on their fence before returning. The next draw on this
// device can reuse its staging allocation, attachments and compiled state.
struct DrawResources {
    vr::DeviceMemory memory{nullptr};
    vr::Buffer buffer{nullptr};
    size_t capacity{};
    std::optional<Image> color_target,depth_target;
    std::array<std::optional<Image>,Context::max_draw_textures> sampled;
    // Strong ownership avoids reusing the address of a destroyed snapshot.
    std::array<std::shared_ptr<const TexturePixels>,Context::max_draw_textures> uploaded;
    struct CachedSampler {
        std::array<unsigned,4> key;
        vr::Sampler handle;
    };
    std::array<std::optional<CachedSampler>,Context::max_draw_textures> samplers;
    struct Bindings {
        static constexpr vk::DescriptorPoolSize demand{combined,Context::max_draw_textures};
        vr::DescriptorPool pool;
        vr::DescriptorSets sets;
        explicit Bindings(Device& d):
            pool(d.device,vk::DescriptorPoolCreateInfo(vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,1,demand)),
            sets(d.device,vk::DescriptorSetAllocateInfo(*pool,*d.descriptors)) {}
    };
    // Declared after images/samplers, so sets are freed before their resources.
    std::optional<Bindings> descriptors;
    unsigned bound_count{};
    vk::Sampler sampler(Device& d,unsigned slot,const Texture& tex,DrawWork& work) {
        const std::array key{tex.min,tex.mag,tex.s,tex.t};
        auto& entry=samplers.at(slot);
        if(!entry || entry->key!=key) {
            vk::SamplerCreateInfo info;
            info.setMinFilter(filter(tex.min)).setMagFilter(filter(tex.mag))
                .setAddressModeU(wrap(tex.s)).setAddressModeV(wrap(tex.t));
            auto next=vr::Sampler(d.device,info);
            bound_count=0;
            entry=CachedSampler{key,std::move(next)};
            ++work.samplers;
        }
        return *entry->handle;
    }
    struct State {
        std::array<uint32_t,10> fixed;
        std::optional<Frame::Stencil> front,back;
        Frame::Cull cull;
        bool clockwise_front;
        bool operator==(const State&) const=default;
    };
    struct Compiled {
        State state;
        std::vector<uint32_t> vs,fs;
        vr::Pipeline handle;
    };
    std::list<Compiled> compiled;
    struct Submission {
        vr::CommandPool pool;
        vr::CommandBuffers buffers;
        vr::Fence fence;
        bool recorded{},pending{};
        explicit Submission(Device& d):
            pool(d.device,vk::CommandPoolCreateInfo({},d.family)),
            buffers(d.device,vk::CommandBufferAllocateInfo(*pool,vk::CommandBufferLevel::ePrimary,1)),
            fence(d.device,vk::FenceCreateInfo{}) {}
        void wait(Device& d) {
            if(!pending) return;
            if(d.device.waitForFences(*fence,true,UINT64_MAX)!=vk::Result::eSuccess)
                throw std::runtime_error("Vulkan draw did not complete");
            pending=false;
        }
        void recycle(Device& d) {
            wait(d);
            // Also discard a previous recording abandoned before submission.
            if(recorded) {pool.reset();recorded=false;}
        }
        vr::CommandBuffer& begin() {
            recorded=true;
            buffers[0].begin(vk::CommandBufferBeginInfo(vk::CommandBufferUsageFlagBits::eOneTimeSubmit));
            return buffers[0];
        }
        void complete(Device& d) {
            buffers[0].end();
            vk::SubmitInfo info;info.setCommandBuffers(*buffers[0]);
            d.device.resetFences(*fence);
            d.queue.submit(info,*fence);pending=true;
            wait(d);
        }
    };
    // Last declared GPU handles: free command resources before their inputs.
    std::optional<Submission> submission;
    void reserve(Device& d,size_t bytes) {
        if(capacity>=bytes) return;
        using B=vk::BufferUsageFlagBits;
        vr::Buffer next(d.device,vk::BufferCreateInfo({},bytes,B::eTransferSrc|B::eTransferDst|B::eVertexBuffer|B::eIndexBuffer));
        auto allocation=d.allocate(next.getMemoryRequirements(),
            vk::MemoryPropertyFlagBits::eHostVisible|vk::MemoryPropertyFlagBits::eHostCoherent);
        next.bindMemory(*allocation,0);
        buffer=std::move(next);
        memory=std::move(allocation);
        capacity=bytes;
    }
    Image& zeta(Device& d,unsigned width,unsigned height) {
        if(!depth_target || depth_target->size.width!=width || depth_target->size.height!=height)
            depth_target.emplace(d,width,height,Usage::eDepthStencilAttachment|Usage::eTransferSrc,
                                 depth_format,depth_stencil);
        return *depth_target;
    }
    Image& image(Device& d,unsigned width,unsigned height,bool texture,unsigned binding=0) {
        auto& slot=texture?sampled.at(binding):color_target;
        if(!slot || slot->size.width!=width || slot->size.height!=height) {
            if(texture) {uploaded[binding].reset();bound_count=0;}
            slot.emplace(d,width,height,texture?vk::ImageUsageFlags(Usage::eSampled):Usage::eColorAttachment|Usage::eTransferSrc);
        }
        return *slot;
    }
};
}

DrawWork draw_vulkan_textures(PipelineView shaders,std::span<const Context::InlineVertex> vertices,
                                      std::span<const Texture> textures,Frame& frame) {
    if(textures.size()>Context::max_draw_textures ||
       textures.size()!=static_cast<unsigned>(std::popcount(shaders.fragment.textures)))
        throw std::runtime_error("invalid GCM texture binding count");
    for(const auto& tex:textures)
        if(!tex.width || !tex.height || tex.width>4096 || tex.height>4096 ||
           tex.pixels().size()!=size_t(tex.width)*tex.height*4) throw std::runtime_error("invalid GCM draw bounds");
    if(!frame.width || !frame.height || frame.width>4096 || frame.height>4096 ||
       vertices.empty() || vertices.size()>65536 ||
       !frame.w || !frame.h || frame.x>=frame.width || frame.y>=frame.height ||
       frame.w>frame.width-frame.x || frame.h>frame.height-frame.y) throw std::runtime_error("invalid GCM draw bounds");
    unsigned previous_end=0;
    for(const auto& r:frame.restarted) {
        if((frame.mode<5 || frame.mode>9) || r.first<previous_end || r.first>vertices.size() ||
           r.count>vertices.size()-r.first || r.count<3) throw std::runtime_error("invalid GCM primitive restart range");
        previous_end=r.first+r.count;
    }
    const size_t rowBytes=4*frame.w,clipBytes=rowBytes*frame.h;
    const bool packed=frame.rgba.size()==clipBytes;
    if(!packed && frame.rgba.size()!=4*frame.width*frame.height)
        throw std::runtime_error("invalid GCM color backing");
    auto copyClip=[&](uint8_t* staging,bool upload) {
        auto copy=[&](uint8_t* host,uint8_t* gpu,size_t n) {
            if(upload) std::memcpy(gpu,host,n); else std::memcpy(host,gpu,n);
        };
        if(packed) copy(frame.rgba.data(),staging,clipBytes);
        else for(unsigned i=0;i<frame.h;++i)
            copy(frame.rgba.data()+4*((frame.y+i)*frame.width+frame.x),staging+rowBytes*i,rowBytes);
    };
    const bool depth=!frame.depth.empty(),stencil=frame.stencil.has_value();
    const auto n=size_t(frame.w)*frame.h;
    if((depth && frame.depth.size()!=n) || ((frame.depth_func || stencil) && !depth) ||
       (frame.depth_write && !frame.depth_func) || (stencil && frame.stencil_values.size()!=n) || (frame.back_stencil && !stencil))
        throw std::runtime_error("invalid GCM depth/stencil backing");
    const auto test=frame.depth_func?comparison(frame.depth_func):vk::CompareOp::eAlways;
    auto stencil_state=[](const Frame::Stencil& v) {
        return vk::StencilOpState(stencil_op(v.fail),stencil_op(v.pass),
            stencil_op(v.depth_fail),comparison(v.func),v.read_mask,v.write_mask,v.ref);
    };
    const bool stencil_write=frame.writes_stencil();
    auto& d=backend();
    auto& pass=d.render_pass(depth,stencil);
    auto& dev=d.device;
    static thread_local DrawResources resources;
    if(resources.submission) resources.submission->recycle(d);
    const QuadElements quads(frame.mode,static_cast<unsigned>(vertices.size()),frame.restarted);
    const size_t indexPos=vertices.size_bytes();
    // Quad groups contribute twelve bytes each; RGBA transfers remain 4-byte aligned.
    size_t colorPos=indexPos+quads.count()*sizeof(uint16_t);
    struct Transfer {TextureRect rect{};size_t pos{},bytes{};bool patch{};};
    std::array<Transfer,Context::max_draw_textures> transfers{};
    DrawWork work;
    for(unsigned slot=0;slot<textures.size();++slot) {
        const auto& tex=textures[slot];
        const auto& image=resources.sampled[slot];
        const auto& previous=resources.uploaded[slot];
        const bool same_extent=image && image->size.width==tex.width && image->size.height==tex.height;
        if(same_extent && tex.snapshot && previous==tex.snapshot) continue;
        auto& t=transfers[slot];
        // Never apply a patch just because dimensions match: another context
        // or a change of logical sampler may have replaced this binding's image.
        t.patch=same_extent && tex.snapshot && tex.delta && tex.delta->previous &&
            previous==tex.delta->previous && tex.delta->rect.inside(tex.width,tex.height);
        t.rect=t.patch?tex.delta->rect:TextureRect{0,0,tex.width,tex.height};
        t.pos=colorPos;t.bytes=t.rect.bytes();colorPos+=t.bytes;
        ++work.count;work.partial+=t.patch;work.bytes+=t.bytes;
    }
    const size_t depthPos=colorPos+clipBytes,stencilPos=depthPos+frame.depth.size()*sizeof(uint32_t);
    const size_t size=stencilPos+(stencil?frame.stencil_values.size():0);
    resources.reserve(d,size);
    auto& buffer=resources.buffer;
    auto& memory=resources.memory;
    auto data=static_cast<uint8_t*>(memory.mapMemory(0,size));
    std::memcpy(data,vertices.data(),vertices.size_bytes());
    quads.write(data+indexPos);
    for(unsigned slot=0;slot<textures.size();++slot) {
        const auto& t=transfers[slot];
        if(!t.bytes) continue;
        const auto& tex=textures[slot];
        const auto texels=tex.pixels();
        if(t.patch) {
            const auto& r=t.rect;
            const auto row_bytes=4*r.width;
            for(unsigned y=0;y<r.height;++y)
                std::memcpy(data+t.pos+y*row_bytes,texels.data()+4*((r.y+y)*tex.width+r.x),row_bytes);
        } else std::memcpy(data+t.pos,texels.data(),t.bytes);
    }
    copyClip(data+colorPos,true);
    if(depth) std::memcpy(data+depthPos,frame.depth.data(),clipBytes);
    if(stencil) std::memcpy(data+stencilPos,frame.stencil_values.data(),n);
    memory.unmapMemory();
    auto& target=resources.image(d,frame.width,frame.height,false);
    auto* zeta=depth?&resources.zeta(d,frame.width,frame.height):nullptr;
    std::array views{*target.view,zeta?*zeta->view:vk::ImageView{}};
    vk::FramebufferCreateInfo fb_info;
    fb_info.setRenderPass(*pass).setWidth(frame.width).setHeight(frame.height).setLayers(1)
        .setAttachmentCount(depth?2:1).setPAttachments(views.data());
    vr::Framebuffer fb(dev,fb_info);
    auto& pipelines=resources.compiled;
    const DrawResources::State key{{frame.mode,frame.mask,frame.blend,frame.blend?frame.src:0,
        frame.blend?frame.dst:0,frame.blend?frame.equation:0,shaders.vertex.inputs,
        depth,frame.depth_func,frame.depth_write},frame.stencil,frame.back_stencil,frame.cull,frame.clockwise_front};
    auto hit=std::ranges::find_if(pipelines,[&](const auto& item) {
        return item.state==key && item.vs==shaders.vertex.words && item.fs==shaders.fragment.words;
    });
    if(hit!=pipelines.end()) pipelines.splice(pipelines.begin(),pipelines,hit);
    else {
        auto module=[&](const Shader& s){return vr::ShaderModule(dev,vk::ShaderModuleCreateInfo({},s.words.size()*4,s.words.data()));};
        auto vs=module(shaders.vertex),fs=module(shaders.fragment);
        std::array stages{
            vk::PipelineShaderStageCreateInfo({},vk::ShaderStageFlagBits::eVertex,*vs,"main"),
            vk::PipelineShaderStageCreateInfo({},vk::ShaderStageFlagBits::eFragment,*fs,"main")};
        vk::VertexInputBindingDescription binding(0,sizeof(Context::InlineVertex),vk::VertexInputRate::eVertex);
        std::vector<vk::VertexInputAttributeDescription> attrs;
        for(unsigned i=0;i<16;i++) if(shaders.vertex.inputs&(1u<<i))
            attrs.emplace_back(i,0,vk::Format::eR32G32B32A32Sfloat,i*16);
        vk::PipelineVertexInputStateCreateInfo input({},binding,attrs);
        vk::PipelineInputAssemblyStateCreateInfo assemble({},topology(frame.mode));
        vk::PipelineViewportStateCreateInfo view;
        view.setViewportCount(1).setScissorCount(1);
        const std::array dynamicStates{vk::DynamicState::eViewport,vk::DynamicState::eScissor,vk::DynamicState::eBlendConstants};
        vk::PipelineDynamicStateCreateInfo dynamic({},dynamicStates);
        vk::PipelineRasterizationStateCreateInfo raster;
        vk::CullModeFlags cull{};
        if(frame.cull==Frame::Cull::Front || frame.cull==Frame::Cull::Both) cull|=vk::CullModeFlagBits::eFront;
        if(frame.cull==Frame::Cull::Back || frame.cull==Frame::Cull::Both) cull|=vk::CullModeFlagBits::eBack;
        raster.setLineWidth(1).setCullMode(cull)
              .setFrontFace(frame.clockwise_front?vk::FrontFace::eClockwise:vk::FrontFace::eCounterClockwise);
        vk::PipelineMultisampleStateCreateInfo samples;
        vk::PipelineColorBlendAttachmentState state;
        state.setColorWriteMask(vk::ColorComponentFlags(frame.mask)).setBlendEnable(frame.blend);
        if(frame.blend) {
            // PSL1GHT SetBlendEquation packs color low, alpha high.
            state.setColorBlendOp(blend_op(static_cast<uint16_t>(frame.equation)))
                 .setAlphaBlendOp(blend_op(static_cast<uint16_t>(frame.equation>>16)));
            state.setSrcColorBlendFactor(factor(frame.src)).setDstColorBlendFactor(factor(frame.dst))
                 .setSrcAlphaBlendFactor(factor(frame.src>>16)).setDstAlphaBlendFactor(factor(frame.dst>>16));
        }
        vk::PipelineColorBlendStateCreateInfo blend;
        blend.setAttachments(state);
        vk::PipelineDepthStencilStateCreateInfo zstate;
        zstate.setDepthTestEnable(frame.depth_func!=0).setDepthWriteEnable(frame.depth_write)
              .setDepthCompareOp(test).setStencilTestEnable(stencil);
        if(stencil) {
            const auto front=stencil_state(*frame.stencil);
            zstate.setFront(front).setBack(frame.back_stencil?stencil_state(*frame.back_stencil):front);
        }
        vk::GraphicsPipelineCreateInfo info;
        info.setStages(stages).setPVertexInputState(&input).setPInputAssemblyState(&assemble)
            .setPViewportState(&view).setPRasterizationState(&raster).setPMultisampleState(&samples)
            .setPColorBlendState(&blend).setPDynamicState(&dynamic).setLayout(*d.layout).setRenderPass(*pass);
        if(depth) info.setPDepthStencilState(&zstate);
        pipelines.push_front({key,shaders.vertex.words,shaders.fragment.words,vr::Pipeline(dev,d.cache,info)});
        if(pipelines.size()>32) pipelines.pop_back();
    }
    auto& pipeline=pipelines.front().handle;
    if(!resources.submission) {resources.submission.emplace(d);++work.command_setups;}
    auto& cmd=resources.submission->begin();
    const vk::Rect2D clip({int(frame.x),int(frame.y)},{frame.w,frame.h});
    const vk::BufferImageCopy copyRegion(colorPos,0,0,vk::ImageSubresourceLayers(color,0,0,1),
        {int(frame.x),int(frame.y),0},{frame.w,frame.h,1});
    target.barrier(cmd,Layout::eUndefined,Layout::eTransferDstOptimal,Stage::eTopOfPipe,Stage::eTransfer,
        {},Access::eTransferWrite);
    cmd.copyBufferToImage(*buffer,*target.image,Layout::eTransferDstOptimal,copyRegion);
    target.barrier(cmd,Layout::eTransferDstOptimal,Layout::eColorAttachmentOptimal,Stage::eTransfer,
        Stage::eColorAttachmentOutput,Access::eTransferWrite,Access::eColorAttachmentRead|Access::eColorAttachmentWrite);
    auto depthRegion=copyRegion;
    depthRegion.setBufferOffset(depthPos).setImageSubresource(vk::ImageSubresourceLayers(depth_aspect,0,0,1));
    auto stencilRegion=copyRegion;
    stencilRegion.setBufferOffset(stencilPos)
                 .setImageSubresource(vk::ImageSubresourceLayers(vk::ImageAspectFlagBits::eStencil,0,0,1));
    if(zeta) {
        zeta->barrier(cmd,Layout::eUndefined,Layout::eTransferDstOptimal,Stage::eTopOfPipe,
            Stage::eTransfer,{},Access::eTransferWrite);
        cmd.copyBufferToImage(*buffer,*zeta->image,Layout::eTransferDstOptimal,depthRegion);
        if(stencil) cmd.copyBufferToImage(*buffer,*zeta->image,Layout::eTransferDstOptimal,stencilRegion);
        zeta->barrier(cmd,Layout::eTransferDstOptimal,Layout::eDepthStencilAttachmentOptimal,
            Stage::eTransfer,depth_tests,Access::eTransferWrite,
            Access::eDepthStencilAttachmentRead|Access::eDepthStencilAttachmentWrite);
    }
    if(!textures.empty()) {
        if(!resources.descriptors) {resources.descriptors.emplace(d);++work.sets;}
        const auto set=*resources.descriptors->sets[0];
        std::array<vk::DescriptorImageInfo,Context::max_draw_textures> infos;
        for(unsigned slot=0;slot<textures.size();++slot) {
            const auto& tex=textures[slot];
            const auto& t=transfers[slot];
            auto& image=resources.image(d,tex.width,tex.height,true,slot);
            if(t.bytes) {
                resources.uploaded[slot].reset();
                if(t.patch) {
                    image.barrier(cmd,Layout::eShaderReadOnlyOptimal,Layout::eTransferDstOptimal,
                        Stage::eFragmentShader,Stage::eTransfer,Access::eShaderRead,Access::eTransferWrite);
                    const auto& r=t.rect;
                    const vk::BufferImageCopy region(t.pos,0,0,vk::ImageSubresourceLayers(color,0,0,1),
                        {int(r.x),int(r.y),0},{r.width,r.height,1});
                    cmd.copyBufferToImage(*buffer,*image.image,Layout::eTransferDstOptimal,region);
                } else image.upload(cmd,*buffer,t.pos);
                image.barrier(cmd,Layout::eTransferDstOptimal,Layout::eShaderReadOnlyOptimal,Stage::eTransfer,
                    Stage::eFragmentShader,Access::eTransferWrite,Access::eShaderRead);
            }
            infos[slot]=vk::DescriptorImageInfo(resources.sampler(d,slot,tex,work),*image.view,Layout::eShaderReadOnlyOptimal);
        }
        // Previous submissions are fenced before draw_vulkan_textures returns.
        // Changing an image or sampler marks both bindings stale even if the
        // driver recycles a numeric handle. Texture byte changes need no rewrite.
        if(resources.bound_count!=textures.size()) {
            for(unsigned slot=0;slot<infos.size();++slot) {
                vk::WriteDescriptorSet write(set,slot,0,1,combined,&infos[slot<textures.size()?slot:0]);
                dev.updateDescriptorSets(write,{});++work.writes;
            }
            resources.bound_count=static_cast<unsigned>(textures.size());
        }
        cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,*d.layout,0,set,{});
    }
    cmd.beginRenderPass(vk::RenderPassBeginInfo(*pass,*fb,clip),vk::SubpassContents::eInline);
    cmd.setViewport(0,vk::Viewport(0,0,float(frame.width),float(frame.height),0,1));
    cmd.setScissor(0,clip);
    if(frame.blend) {
        const auto c=frame.blend_constant;
        const float rgba[]={((c>>16)&255)/255.f,((c>>8)&255)/255.f,(c&255)/255.f,(c>>24)/255.f};
        cmd.setBlendConstants(rgba);
    }
    cmd.bindPipeline(vk::PipelineBindPoint::eGraphics,*pipeline);
    if(shaders.fragment.uses_alpha_reference) {
        const float reference=float(frame.alpha_reference);
        cmd.pushConstants<float>(*d.layout,vk::ShaderStageFlagBits::eFragment,0,reference);
    }
    vk::DeviceSize start=0;
    cmd.bindVertexBuffers(0,*buffer,start);
    if(quads.enabled) {
        if(quads.count()) {
            cmd.bindIndexBuffer(*buffer,indexPos,vk::IndexType::eUint16);
            cmd.drawIndexed(quads.count(),1,0,0,0);
        }
    } else if(!frame.restarted.empty()) {
        for(const auto& r:frame.restarted) cmd.draw(r.count,1,r.first,0);
    } else cmd.draw(uint32_t(vertices.size()),1,0,0);
    cmd.endRenderPass();
    target.barrier(cmd,Layout::eColorAttachmentOptimal,Layout::eTransferSrcOptimal,Stage::eColorAttachmentOutput,
        Stage::eTransfer,Access::eColorAttachmentWrite,Access::eTransferRead);
    cmd.copyImageToBuffer(*target.image,Layout::eTransferSrcOptimal,*buffer,copyRegion);
    if(zeta && (frame.depth_write || stencil_write)) {
        zeta->barrier(cmd,Layout::eDepthStencilAttachmentOptimal,Layout::eTransferSrcOptimal,
            depth_tests,Stage::eTransfer,Access::eDepthStencilAttachmentWrite,Access::eTransferRead);
        if(frame.depth_write) cmd.copyImageToBuffer(*zeta->image,Layout::eTransferSrcOptimal,*buffer,depthRegion);
        if(stencil_write) cmd.copyImageToBuffer(*zeta->image,Layout::eTransferSrcOptimal,*buffer,stencilRegion);
    }
    vk::MemoryBarrier visible(Access::eTransferWrite,Access::eHostRead);
    cmd.pipelineBarrier(Stage::eTransfer,Stage::eHost,{},visible,{},{});
    resources.submission->complete(d);
    for(unsigned slot=0;slot<textures.size();++slot)
        if(transfers[slot].bytes) resources.uploaded[slot]=textures[slot].snapshot;
    data=static_cast<uint8_t*>(memory.mapMemory(0,size));
    copyClip(data+colorPos,false);
    if(depth && frame.depth_write) std::memcpy(frame.depth.data(),data+depthPos,clipBytes);
    if(stencil_write) std::memcpy(frame.stencil_values.data(),data+stencilPos,n);
    memory.unmapMemory();
    return work;
}
#ifdef _WIN32
void present_vulkan(std::span<const uint8_t> pixels,unsigned width,unsigned height) {
    if(!width || !height || width>4096 || height>4096 || pixels.size()!=width*height*4)
        throw std::runtime_error("invalid GCM scanout bounds");
    // A PPU-written buffer can be presented before draw_vulkan is called.
    // Initialize the device first so it outlives the thread-local swapchain.
    auto& device=backend();
    static thread_local std::optional<Win32Swapchain> window;
    if(!window) window.emplace(device,width,height);
    try { window->show(pixels,width,height); }
    catch(const vk::OutOfDateKHRError&) {window->rebuild();}
}
#endif
}
