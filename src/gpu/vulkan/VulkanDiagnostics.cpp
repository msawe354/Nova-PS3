#include <vulkan/vulkan_raii.hpp>
#include <fstream>
#include <iostream>
#include <vector>
#include <cstring>
#include <stdexcept>
#include <array>
#include "rsx/fifo/FIFOParser.hpp"
#include <chrono>
#include <algorithm>

namespace vr = vk::raii;
int main() try {
    std::ifstream file("texture.spv",std::ios::binary|std::ios::ate);
    auto bytes=file.tellg();
    if(bytes<=0 || bytes>1048576 || bytes%4) throw std::runtime_error("invalid texture.spv");
    std::vector<uint32_t> code(bytes/4);
    if(!file.seekg(0).read(reinterpret_cast<char*>(code.data()),bytes))
        throw std::runtime_error("shader read failed");
    vr::Context context;
    vk::ApplicationInfo app("NOVA",1,"NovaRSX",1,VK_API_VERSION_1_0);
    vr::Instance instance(context,vk::InstanceCreateInfo({},&app));
    vr::PhysicalDevices devices(instance);
    if(devices.empty()) throw std::runtime_error("No Vulkan devices");
    auto gpu=devices.begin();
    for(auto i=devices.begin();i!=devices.end();++i)
        if(i->getProperties().deviceType==vk::PhysicalDeviceType::eDiscreteGpu) gpu=i;
    auto families=gpu->getQueueFamilyProperties();
    uint32_t family=0;
    while(family<families.size() && !(families[family].queueFlags & vk::QueueFlagBits::eCompute)) ++family;
    if(family==families.size()) throw std::runtime_error("No compute queue");
    float priority=1;
    vk::DeviceQueueCreateInfo q({},family,1,&priority);
    vr::Device device(*gpu,vk::DeviceCreateInfo({},q));
    vr::Queue queue(device,family,0);
    constexpr unsigned width=64,height=32,n=width*height;
    constexpr size_t surface=1280*720*4;
    constexpr size_t size=n*8+surface;
    vr::DeviceMemory memory(nullptr);
    vr::Buffer buffer(device,vk::BufferCreateInfo({},size,vk::BufferUsageFlagBits::eStorageBuffer |
        vk::BufferUsageFlagBits::eTransferDst));
    auto req=buffer.getMemoryRequirements();
    auto props=gpu->getMemoryProperties();
    auto flags=vk::MemoryPropertyFlagBits::eHostVisible|vk::MemoryPropertyFlagBits::eHostCoherent;
    unsigned type=0;
    while(type<props.memoryTypeCount && (!(req.memoryTypeBits&(1u<<type)) ||
          (props.memoryTypes[type].propertyFlags&flags)!=flags)) ++type;
    if(type==props.memoryTypeCount) throw std::runtime_error("No coherent memory");
    memory=vr::DeviceMemory(device,vk::MemoryAllocateInfo(req.size,type));
    buffer.bindMemory(*memory,0);
    auto data=static_cast<uint32_t*>(memory.mapMemory(0,size));
    for(unsigned i=0;i<n;++i) {
        data[i]=0x770000ffu|(i<<8);
        data[n+i]=0;
    }
    memory.unmapMemory();
    auto stage=vk::ShaderStageFlagBits::eCompute;
    auto storage=vk::DescriptorType::eStorageBuffer;
    vk::DescriptorSetLayoutBinding binding(0,storage,1,stage);
    vr::DescriptorSetLayout layout(device,vk::DescriptorSetLayoutCreateInfo({},binding));
    vk::PushConstantRange range(stage,0,20);
    vr::PipelineLayout pipelineLayout(device,vk::PipelineLayoutCreateInfo({},*layout,range));
    vr::ShaderModule module(device,vk::ShaderModuleCreateInfo({},code.size()*4,code.data()));
    vk::PipelineShaderStageCreateInfo shader({},stage,*module,"main");
    vr::Pipeline pipeline(device,nullptr,vk::ComputePipelineCreateInfo({},shader,*pipelineLayout));
    vk::DescriptorPoolSize count(storage,1);
    vr::DescriptorPool pool(device,vk::DescriptorPoolCreateInfo(vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,1,count));
    vr::DescriptorSets sets(device,vk::DescriptorSetAllocateInfo(*pool,*layout));
    vk::DescriptorBufferInfo info(*buffer,0,size);
    vk::WriteDescriptorSet write(*sets[0],0,0,1,storage,nullptr,&info);
    device.updateDescriptorSets(write,{});
    vr::CommandPool commands(device,vk::CommandPoolCreateInfo({},family));
    vr::CommandBuffers list(device,vk::CommandBufferAllocateInfo(*commands,vk::CommandBufferLevel::ePrimary,1));
    auto& cmd=list[0];
    cmd.begin({});
    cmd.bindPipeline(vk::PipelineBindPoint::eCompute,*pipeline);
    cmd.bindDescriptorSets(vk::PipelineBindPoint::eCompute,*pipelineLayout,0,*sets[0],{});
    std::array<uint32_t,5> shape{width,height,0,0,0};
    cmd.pushConstants<uint32_t>(*pipelineLayout,stage,0,shape);
    cmd.dispatch(width/8,height/8,1);
    vk::MemoryBarrier barrier(vk::AccessFlagBits::eShaderWrite,vk::AccessFlagBits::eHostRead);
    cmd.pipelineBarrier(vk::PipelineStageFlagBits::eComputeShader,vk::PipelineStageFlagBits::eHost,{},barrier,{},{});
    auto cpu=nova::rsx::clear_program();
    // Replace R and B in two successive writes to the same method.
    cpu.store(140,0x41d90); cpu.store(144,0x12ab34cdu);
    cpu.store(148,0x40081d94); cpu.store(152,0x10); cpu.store(156,0x40);
    nova::rsx::State state;
    auto compute=vk::PipelineStageFlagBits::eComputeShader;
    auto transfer=vk::PipelineStageFlagBits::eTransfer;
    auto source=vk::AccessFlagBits::eTransferWrite|vk::AccessFlagBits::eShaderWrite;
    vk::MemoryBarrier sync(source,source|vk::AccessFlagBits::eShaderRead);
    nova::rsx::drain(cpu,128,160,state,[&](uint32_t argb,uint32_t mask) {
        cmd.pipelineBarrier(compute|transfer,compute|transfer,{},sync,{},{});
        if(mask==UINT32_MAX) cmd.fillBuffer(*buffer,n*8,surface,argb);
        else {
            shape={1280,720,2*n,argb,mask};
            cmd.pushConstants<uint32_t>(*pipelineLayout,stage,0,shape);
            cmd.dispatch(160,90,1);
        }
    });
    vk::MemoryBarrier visible(source,vk::AccessFlagBits::eHostRead);
    cmd.pipelineBarrier(transfer|compute,vk::PipelineStageFlagBits::eHost,{},visible,{},{});
    cmd.end();
    vk::SubmitInfo submit;
    submit.setCommandBuffers(*cmd);
    queue.submit(submit);
    queue.waitIdle();
    // Reuse the pipeline and recorded command buffer. Fence each sample.
    vr::Fence fence(device,vk::FenceCreateInfo{});
    std::array<double,31> times{};
    for(auto& ms:times) {
        device.resetFences(*fence);
        auto begin=std::chrono::steady_clock::now();
        queue.submit(submit,*fence);
        if(device.waitForFences(*fence,true,UINT64_MAX)!=vk::Result::eSuccess)
            throw std::runtime_error("GPU wait failed");
        ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
    }
    std::sort(times.begin(),times.end());
    data=static_cast<uint32_t*>(memory.mapMemory(0,size));
    unsigned errors=0;
    for(unsigned i=0;i<n;++i) {
        unsigned x=0,y=0;
        for(unsigned b=0;b<6;b++) {
            x|=((i>>(2*b))&1)<<b;
            y|=((i>>(2*b+1))&1)<<b;
        }
        errors+=data[n+y*width+x]!=(0xff770000u|i);
    }
    unsigned bad=0;
    for(unsigned i=0;i<surface/4;i++) bad+=data[2*n+i]!=0xffab5acdu;
    memory.unmapMemory();
    std::cout<<gpu->getProperties().deviceName.data()<<" | Vulkan | texture "<<n-errors<<"/"<<n
             <<" | 720p clear errors: "<<bad<<" | median submit + wait: "<<times[15]<<" ms\n";
    return (errors || bad)?1:0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
