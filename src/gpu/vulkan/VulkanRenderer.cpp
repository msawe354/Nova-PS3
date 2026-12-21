#include "gpu/vulkan/VulkanRenderer.hpp"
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
constexpr auto combined=vk::DescriptorType::eCombinedImageSampler;

struct Device {
    vr::Context context;
    vr::Instance instance{nullptr};
    vr::PhysicalDevice gpu{nullptr};
    vr::Device device{nullptr};
    vr::Queue queue{nullptr};
    vr::DescriptorSetLayout descriptors{nullptr};
    vr::PipelineLayout layout{nullptr};
    vr::RenderPass pass{nullptr};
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
        layout=vr::PipelineLayout(device,vk::PipelineLayoutCreateInfo({},*descriptors));
        vk::AttachmentDescription attachment({},pixel,vk::SampleCountFlagBits::e1,
            vk::AttachmentLoadOp::eLoad,vk::AttachmentStoreOp::eStore,
            vk::AttachmentLoadOp::eDontCare,vk::AttachmentStoreOp::eDontCare,
            Layout::eColorAttachmentOptimal,Layout::eColorAttachmentOptimal);
        vk::AttachmentReference ref(0,Layout::eColorAttachmentOptimal);
        vk::SubpassDescription sub;
        sub.setPipelineBindPoint(vk::PipelineBindPoint::eGraphics).setColorAttachments(ref);
        pass=vr::RenderPass(device,vk::RenderPassCreateInfo({},attachment,sub));
        cache=vr::PipelineCache(device,vk::PipelineCacheCreateInfo{});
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
    Image(Device& d,unsigned w,unsigned h,vk::ImageUsageFlags flags):size(w,h,1) {
        image=vr::Image(d.device,vk::ImageCreateInfo({},vk::ImageType::e2D,pixel,size,
            1,1,vk::SampleCountFlagBits::e1,vk::ImageTiling::eOptimal,flags|Usage::eTransferDst));
        memory=d.allocate(image.getMemoryRequirements(),vk::MemoryPropertyFlagBits::eDeviceLocal);
        image.bindMemory(*memory,0);
        view=vr::ImageView(d.device,vk::ImageViewCreateInfo({},*image,vk::ImageViewType::e2D,
            pixel,{},vk::ImageSubresourceRange(color,0,1,0,1)));
    }
    vk::BufferImageCopy region(size_t pos) const {
        return {pos,0,0,vk::ImageSubresourceLayers(color,0,0,1),{},size};
    }
    void barrier(vr::CommandBuffer& cmd,Layout from,Layout to,Stage src,Stage dst,
                 vk::AccessFlags before,vk::AccessFlags after) {
        vk::ImageMemoryBarrier b(before,after,from,to,VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,
                                 *image,vk::ImageSubresourceRange(color,0,1,0,1));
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
vk::PrimitiveTopology topology(unsigned v) {
    switch(v) {
    case 5:return vk::PrimitiveTopology::eTriangleList;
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
    std::optional<Image> color_target,sampled;
    struct Compiled {
        std::array<uint32_t,7> state;
        std::vector<uint32_t> vs,fs;
        vr::Pipeline handle;
    };
    std::list<Compiled> compiled;
    void reserve(Device& d,size_t bytes) {
        if(capacity>=bytes) return;
        using B=vk::BufferUsageFlagBits;
        vr::Buffer next(d.device,vk::BufferCreateInfo({},bytes,B::eTransferSrc|B::eTransferDst|B::eVertexBuffer));
        auto allocation=d.allocate(next.getMemoryRequirements(),
            vk::MemoryPropertyFlagBits::eHostVisible|vk::MemoryPropertyFlagBits::eHostCoherent);
        next.bindMemory(*allocation,0);
        buffer=std::move(next);
        memory=std::move(allocation);
        capacity=bytes;
    }
    Image& image(Device& d,unsigned width,unsigned height,bool texture) {
        auto& slot=texture?sampled:color_target;
        if(!slot || slot->size.width!=width || slot->size.height!=height)
            slot.emplace(d,width,height,texture?vk::ImageUsageFlags(Usage::eSampled):Usage::eColorAttachment|Usage::eTransferSrc);
        return *slot;
    }
};
}

void draw_vulkan(const Pipeline& shaders,std::span<const Context::InlineVertex> vertices,
                 const Texture& tex,Frame& frame) {
    if(!frame.width || !frame.height || frame.width>4096 || frame.height>4096 ||
       vertices.empty() || vertices.size()>65536 ||
       !frame.w || !frame.h || frame.x>=frame.width || frame.y>=frame.height ||
       frame.w>frame.width-frame.x || frame.h>frame.height-frame.y ||
       (shaders.fragment.textures && (!tex.width || !tex.height || tex.width>4096 || tex.height>4096 ||
         tex.rgba.size()!=tex.width*tex.height*4))) throw std::runtime_error("invalid GCM draw bounds");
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
    auto& d=backend();
    auto& dev=d.device;
    size_t texPos=vertices.size_bytes(),colorPos=texPos+tex.rgba.size(),size=colorPos+clipBytes;
    static thread_local DrawResources resources;
    resources.reserve(d,size);
    auto& buffer=resources.buffer;
    auto& memory=resources.memory;
    auto data=static_cast<uint8_t*>(memory.mapMemory(0,size));
    std::memcpy(data,vertices.data(),vertices.size_bytes());
    if(!tex.rgba.empty()) std::memcpy(data+texPos,tex.rgba.data(),tex.rgba.size());
    copyClip(data+colorPos,true);
    memory.unmapMemory();
    auto& target=resources.image(d,frame.width,frame.height,false);
    vr::Framebuffer fb(dev,vk::FramebufferCreateInfo({},*d.pass,*target.view,frame.width,frame.height,1));
    auto& pipelines=resources.compiled;
    const std::array<uint32_t,7> key{frame.mode,frame.mask,frame.blend,frame.blend?frame.src:0,
        frame.blend?frame.dst:0,frame.blend?frame.equation:0,shaders.vertex.inputs};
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
            if(frame.equation!=0x80068006) throw std::runtime_error("unsupported GCM blend equation");
            state.setSrcColorBlendFactor(factor(frame.src)).setDstColorBlendFactor(factor(frame.dst))
                 .setSrcAlphaBlendFactor(factor(frame.src>>16)).setDstAlphaBlendFactor(factor(frame.dst>>16));
        }
        vk::PipelineColorBlendStateCreateInfo blend;
        blend.setAttachments(state);
        vk::GraphicsPipelineCreateInfo info;
        info.setStages(stages).setPVertexInputState(&input).setPInputAssemblyState(&assemble)
            .setPViewportState(&view).setPRasterizationState(&raster).setPMultisampleState(&samples)
            .setPColorBlendState(&blend).setPDynamicState(&dynamic).setLayout(*d.layout).setRenderPass(*d.pass);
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
    vr::Sampler sampler(nullptr);
    vr::DescriptorPool pool(nullptr);
    vr::DescriptorSets sets(nullptr);
    if(shaders.fragment.textures) {
        auto texture=&resources.image(d,tex.width,tex.height,true);
        texture->upload(cmd,*buffer,texPos);
        texture->barrier(cmd,Layout::eTransferDstOptimal,Layout::eShaderReadOnlyOptimal,Stage::eTransfer,
            Stage::eFragmentShader,Access::eTransferWrite,Access::eShaderRead);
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
    cmd.beginRenderPass(vk::RenderPassBeginInfo(*d.pass,*fb,clip),vk::SubpassContents::eInline);
    cmd.setViewport(0,vk::Viewport(0,0,float(frame.width),float(frame.height),0,1));
    cmd.setScissor(0,clip);
    cmd.bindPipeline(vk::PipelineBindPoint::eGraphics,*pipeline);
    vk::DeviceSize start=0;
    cmd.bindVertexBuffers(0,*buffer,start);
    cmd.draw(uint32_t(vertices.size()),1,0,0);
    cmd.endRenderPass();
    target.barrier(cmd,Layout::eColorAttachmentOptimal,Layout::eTransferSrcOptimal,Stage::eColorAttachmentOutput,
        Stage::eTransfer,Access::eColorAttachmentWrite,Access::eTransferRead);
    cmd.copyImageToBuffer(*target.image,Layout::eTransferSrcOptimal,*buffer,copyRegion);
    vk::MemoryBarrier visible(Access::eTransferWrite,Access::eHostRead);
    cmd.pipelineBarrier(Stage::eTransfer,Stage::eHost,{},visible,{},{});
    cmd.end();
    vk::SubmitInfo submit;
    submit.setCommandBuffers(*cmd);
    vr::Fence done(dev,vk::FenceCreateInfo{});
    d.queue.submit(submit,*done);
    if(dev.waitForFences(*done,true,UINT64_MAX)!=vk::Result::eSuccess)
        throw std::runtime_error("Vulkan draw did not complete");
    data=static_cast<uint8_t*>(memory.mapMemory(0,size));
    copyClip(data+colorPos,false);
    memory.unmapMemory();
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
