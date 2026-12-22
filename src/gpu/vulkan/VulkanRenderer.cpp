#include "gpu/vulkan/VulkanRenderer.hpp"
#include "rsx/geometry/QuadElements.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <vulkan/vulkan_raii.hpp>
#include <algorithm>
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
        vk::DescriptorSetLayoutBinding binding(0,combined,1,vk::ShaderStageFlagBits::eFragment);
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
    std::optional<Image> color_target,sampled,depth_target;
    // Strong ownership avoids reusing the address of a destroyed snapshot.
    std::shared_ptr<const TexturePixels> uploaded;
    struct Compiled {
        std::array<uint32_t,18> state;
        std::vector<uint32_t> vs,fs;
        vr::Pipeline handle;
    };
    std::list<Compiled> compiled;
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
    Image& image(Device& d,unsigned width,unsigned height,bool texture) {
        auto& slot=texture?sampled:color_target;
        if(!slot || slot->size.width!=width || slot->size.height!=height) {
            if(texture) uploaded.reset();
            slot.emplace(d,width,height,texture?vk::ImageUsageFlags(Usage::eSampled):Usage::eColorAttachment|Usage::eTransferSrc);
        }
        return *slot;
    }
};
}

size_t draw_vulkan(const Pipeline& shaders,std::span<const Context::InlineVertex> vertices,
                   const Texture& tex,Frame& frame) {
    const auto texels=tex.pixels();
    if(!frame.width || !frame.height || frame.width>4096 || frame.height>4096 ||
       vertices.empty() || vertices.size()>65536 ||
       !frame.w || !frame.h || frame.x>=frame.width || frame.y>=frame.height ||
       frame.w>frame.width-frame.x || frame.h>frame.height-frame.y ||
       (shaders.fragment.textures && (!tex.width || !tex.height || tex.width>4096 || tex.height>4096 ||
         texels.size()!=tex.width*tex.height*4))) throw std::runtime_error("invalid GCM draw bounds");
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
       (frame.depth_write && !frame.depth_func) || (stencil && frame.stencil_values.size()!=n))
        throw std::runtime_error("invalid GCM depth/stencil backing");
    const auto test=frame.depth_func?comparison(frame.depth_func):vk::CompareOp::eAlways;
    vk::StencilOpState stencil_state{};
    if(stencil) {
        const auto& v=*frame.stencil;
        stencil_state=vk::StencilOpState(stencil_op(v.fail),stencil_op(v.pass),
            stencil_op(v.depth_fail),comparison(v.func),v.read_mask,v.write_mask,v.ref);
    }
    const bool stencil_write=stencil && frame.stencil->write_mask;
    auto& d=backend();
    auto& pass=d.render_pass(depth,stencil);
    auto& dev=d.device;
    static thread_local DrawResources resources;
    const bool same_sampled_image=resources.sampled &&
        resources.sampled->size.width==tex.width && resources.sampled->size.height==tex.height;
    const bool upload=shaders.fragment.textures &&
        (!tex.snapshot || resources.uploaded!=tex.snapshot || !same_sampled_image);
    // A patch is valid only against its precise predecessor already in this
    // image. Matching addresses or dimensions is insufficient (e.g. another
    // guest context may have used the staging/image slot since the old draw).
    const bool patch=upload && same_sampled_image && tex.snapshot && tex.delta && tex.delta->previous &&
        resources.uploaded==tex.delta->previous && tex.delta->rect.inside(tex.width,tex.height);
    const auto rect=patch?tex.delta->rect:TextureRect{0,0,tex.width,tex.height};
    const size_t upload_bytes=upload?rect.bytes():0;
    const QuadElements quads(frame.mode,static_cast<unsigned>(vertices.size()));
    const size_t indexPos=vertices.size_bytes();
    // Quad groups contribute twelve bytes each; transfer offsets remain 4-byte aligned.
    const size_t texPos=indexPos+quads.count()*sizeof(uint16_t),colorPos=texPos+upload_bytes;
    const size_t depthPos=colorPos+clipBytes,stencilPos=depthPos+frame.depth.size()*sizeof(uint32_t);
    const size_t size=stencilPos+(stencil?frame.stencil_values.size():0);
    resources.reserve(d,size);
    auto& buffer=resources.buffer;
    auto& memory=resources.memory;
    auto data=static_cast<uint8_t*>(memory.mapMemory(0,size));
    std::memcpy(data,vertices.data(),vertices.size_bytes());
    quads.write(data+indexPos);
    if(patch) {
        const auto row_bytes=4*rect.width;
        for(unsigned y=0;y<rect.height;++y)
            std::memcpy(data+texPos+y*row_bytes,texels.data()+4*((rect.y+y)*tex.width+rect.x),row_bytes);
    } else if(upload) std::memcpy(data+texPos,texels.data(),upload_bytes);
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
    const auto sref=frame.stencil.value_or(Frame::Stencil{});
    const std::array<uint32_t,18> key{frame.mode,frame.mask,frame.blend,frame.blend?frame.src:0,
        frame.blend?frame.dst:0,frame.blend?frame.equation:0,shaders.vertex.inputs,
        depth,frame.depth_func,frame.depth_write,stencil,
        sref.func,sref.ref,sref.read_mask,sref.write_mask,sref.fail,sref.depth_fail,sref.pass};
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
        const std::array dynamicStates{vk::DynamicState::eViewport,vk::DynamicState::eScissor};
        vk::PipelineDynamicStateCreateInfo dynamic({},dynamicStates);
        vk::PipelineRasterizationStateCreateInfo raster;
        raster.setLineWidth(1).setCullMode(vk::CullModeFlagBits::eNone);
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
        if(stencil) zstate.setFront(stencil_state).setBack(stencil_state);
        vk::GraphicsPipelineCreateInfo info;
        info.setStages(stages).setPVertexInputState(&input).setPInputAssemblyState(&assemble)
            .setPViewportState(&view).setPRasterizationState(&raster).setPMultisampleState(&samples)
            .setPColorBlendState(&blend).setPDynamicState(&dynamic).setLayout(*d.layout).setRenderPass(*pass);
        if(depth) info.setPDepthStencilState(&zstate);
        pipelines.push_front({key,shaders.vertex.words,shaders.fragment.words,vr::Pipeline(dev,d.cache,info)});
        if(pipelines.size()>32) pipelines.pop_back();
    }
    auto& pipeline=pipelines.front().handle;
    vr::CommandPool commands(dev,vk::CommandPoolCreateInfo({},d.family));
    vr::CommandBuffers list(dev,vk::CommandBufferAllocateInfo(*commands,vk::CommandBufferLevel::ePrimary,1));
    auto& cmd=list[0];
    cmd.begin({});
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
    vr::Sampler sampler(nullptr);
    vr::DescriptorPool pool(nullptr);
    vr::DescriptorSets sets(nullptr);
    if(shaders.fragment.textures) {
        auto texture=&resources.image(d,tex.width,tex.height,true);
        if(upload) {
            resources.uploaded.reset();
            if(patch) {
                // Preserve the untouched image contents. The previous draw
                // has finished (the renderer waits on every submission).
                texture->barrier(cmd,Layout::eShaderReadOnlyOptimal,Layout::eTransferDstOptimal,
                    Stage::eFragmentShader,Stage::eTransfer,Access::eShaderRead,Access::eTransferWrite);
                const vk::BufferImageCopy tex_region(texPos,0,0,vk::ImageSubresourceLayers(color,0,0,1),
                    {int(rect.x),int(rect.y),0},{rect.width,rect.height,1});
                cmd.copyBufferToImage(*buffer,*texture->image,Layout::eTransferDstOptimal,tex_region);
            } else texture->upload(cmd,*buffer,texPos);
            texture->barrier(cmd,Layout::eTransferDstOptimal,Layout::eShaderReadOnlyOptimal,Stage::eTransfer,
                Stage::eFragmentShader,Access::eTransferWrite,Access::eShaderRead);
        }
        vk::SamplerCreateInfo sample;
        sample.setMinFilter(filter(tex.min)).setMagFilter(filter(tex.mag))
              .setAddressModeU(wrap(tex.s)).setAddressModeV(wrap(tex.t));
        sampler=vr::Sampler(dev,sample);
        vk::DescriptorPoolSize count(combined,1);
        pool=vr::DescriptorPool(dev,vk::DescriptorPoolCreateInfo(vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,1,count));
        sets=vr::DescriptorSets(dev,vk::DescriptorSetAllocateInfo(*pool,*d.descriptors));
        vk::DescriptorImageInfo image(*sampler,*texture->view,Layout::eShaderReadOnlyOptimal);
        vk::WriteDescriptorSet write(*sets[0],0,0,1,combined,&image);
        dev.updateDescriptorSets(write,{});
        cmd.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,*d.layout,0,*sets[0],{});
    }
    cmd.beginRenderPass(vk::RenderPassBeginInfo(*pass,*fb,clip),vk::SubpassContents::eInline);
    cmd.setViewport(0,vk::Viewport(0,0,float(frame.width),float(frame.height),0,1));
    cmd.setScissor(0,clip);
    cmd.bindPipeline(vk::PipelineBindPoint::eGraphics,*pipeline);
    if(shaders.fragment.uses_alpha_reference) {
        const float reference=float(frame.alpha_reference);
        cmd.pushConstants<float>(*d.layout,vk::ShaderStageFlagBits::eFragment,0,reference);
    }
    vk::DeviceSize start=0;
    cmd.bindVertexBuffers(0,*buffer,start);
    if(!quads.enabled) cmd.draw(uint32_t(vertices.size()),1,0,0);
    else if(quads.count()) {
        cmd.bindIndexBuffer(*buffer,indexPos,vk::IndexType::eUint16);
        cmd.drawIndexed(quads.count(),1,0,0,0);
    }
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
    cmd.end();
    vk::SubmitInfo submit;
    submit.setCommandBuffers(*cmd);
    vr::Fence done(dev,vk::FenceCreateInfo{});
    d.queue.submit(submit,*done);
    if(dev.waitForFences(*done,true,UINT64_MAX)!=vk::Result::eSuccess)
        throw std::runtime_error("Vulkan draw did not complete");
    if(upload) resources.uploaded=tex.snapshot;
    data=static_cast<uint8_t*>(memory.mapMemory(0,size));
    copyClip(data+colorPos,false);
    if(depth && frame.depth_write) std::memcpy(frame.depth.data(),data+depthPos,clipBytes);
    if(stencil_write) std::memcpy(frame.stencil_values.data(),data+stencilPos,n);
    memory.unmapMemory();
    return upload_bytes;
}
#ifdef _WIN32
void present_vulkan(std::span<const uint8_t> pixels,unsigned width,unsigned height) {
    if(!width || !height || width>4096 || height>4096 || pixels.size()!=width*height*4)
        throw std::runtime_error("invalid GCM scanout bounds");
    static thread_local std::optional<Win32Swapchain> window;
    if(!window) window.emplace(backend(),width,height);
    try { window->show(pixels,width,height); }
    catch(const vk::OutOfDateKHRError&) {window->rebuild();}
}
#endif
}
