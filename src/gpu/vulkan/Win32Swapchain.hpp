#pragma once
// Included by the Vulkan backend after Device. All WSI resources belong to
// the emulation thread. Only scanned out display buffers enter this path.
struct Win32Swapchain {
    struct Window {
        HWND handle{};
        ~Window() {
            if(handle && IsWindow(handle)) {
                RemovePropW(handle,L"NovaGuestInput");
                DestroyWindow(handle);
            }
        }
    } window;
    Device& d;
    vr::SurfaceKHR surface{nullptr};
    vr::SwapchainKHR swap{nullptr};
    vr::DeviceMemory memory{nullptr};
    vr::Buffer buffer{nullptr};
    vr::CommandPool pool{nullptr};
    vr::Semaphore acquired{nullptr};
    std::vector<vr::Semaphore> ready;
    std::vector<vk::Image> images;
    vk::Extent2D size;
    bool hidden{};
    Win32Swapchain(Device& dev,unsigned w,unsigned h):d(dev) {
        auto module=GetModuleHandleW(nullptr);
        constexpr DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX;
        RECT area{0,0,LONG(w),LONG(h)};
        AdjustWindowRect(&area,style,FALSE);
        window.handle=CreateWindowExW(0,L"STATIC",L"NOVA PS3   |   Vulkan",style,
            CW_USEDEFAULT,CW_USEDEFAULT,area.right-area.left,area.bottom-area.top,
            nullptr,nullptr,module,nullptr);
        if(!window.handle) throw std::runtime_error("Cannot create Vulkan output window");
        SetPropW(window.handle,L"NovaGuestInput",window.handle);
        hidden=std::string_view(std::getenv("NOVA_WINDOW"))=="hidden";
        if(!hidden) ShowWindow(window.handle,SW_SHOWNOACTIVATE);
        surface=vr::SurfaceKHR(d.instance,vk::Win32SurfaceCreateInfoKHR({},module,window.handle));
        if(!d.gpu.getSurfaceSupportKHR(d.family,*surface))
            throw std::runtime_error("Vulkan queue cannot present to this window");
        pool=vr::CommandPool(d.device,vk::CommandPoolCreateInfo({},d.family));
        acquired=vr::Semaphore(d.device,vk::SemaphoreCreateInfo{});
        rebuild();
    }
    void rebuild() {
        d.device.waitIdle();
        auto cap=d.gpu.getSurfaceCapabilitiesKHR(*surface);
        auto formats=d.gpu.getSurfaceFormatsKHR(*surface);
        auto fmt=std::ranges::find_if(formats,[](auto a) {
            return a.format==vk::Format::eB8G8R8A8Unorm && a.colorSpace==vk::ColorSpaceKHR::eSrgbNonlinear;
        });
        if(fmt==formats.end() || !(cap.supportedUsageFlags&Usage::eTransferDst))
            throw std::runtime_error("Vulkan surface does not accept BGRA transfers");
        size=cap.currentExtent;
        if(!size.width || !size.height || size.width>8192 || size.height>8192)
            throw std::runtime_error("Invalid Vulkan window size");
        auto n=cap.minImageCount+1;
        if(cap.maxImageCount) n=std::min(n,cap.maxImageCount);
        auto info=vk::SwapchainCreateInfoKHR{};
        info.setSurface(*surface).setMinImageCount(n).setImageFormat(fmt->format)
            .setImageColorSpace(fmt->colorSpace).setImageExtent(size).setImageArrayLayers(1)
            .setImageUsage(Usage::eTransferDst).setPreTransform(cap.currentTransform)
            .setCompositeAlpha(vk::CompositeAlphaFlagBitsKHR::eOpaque)
            .setPresentMode(vk::PresentModeKHR::eFifo).setClipped(true).setOldSwapchain(*swap);
        swap=vr::SwapchainKHR(d.device,info);
        images=swap.getImages();
        ready.clear();
        for(size_t i=0;i<images.size();i++) ready.emplace_back(d.device,vk::SemaphoreCreateInfo{});
        buffer=vr::Buffer(d.device,vk::BufferCreateInfo({},size.width*size.height*4,vk::BufferUsageFlagBits::eTransferSrc));
        memory=d.allocate(buffer.getMemoryRequirements(),
            vk::MemoryPropertyFlagBits::eHostVisible|vk::MemoryPropertyFlagBits::eHostCoherent);
        buffer.bindMemory(*memory,0);
    }
    void show(std::span<const uint8_t> src,unsigned w,unsigned h) {
        MSG msg;
        while(PeekMessageW(&msg,window.handle,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        if(!IsWindow(window.handle)) throw std::runtime_error("Vulkan output window closed");
        if(IsIconic(window.handle)) return;
        auto bytes=size.width*size.height*4;
        auto dst=static_cast<uint8_t*>(memory.mapMemory(0,bytes));
        for(unsigned y=0;y<size.height;y++) {
            auto row=src.data()+4*w*(y*h/size.height);
            for(unsigned x=0;x<size.width;x++) {
                auto pixel=row+4*(x*w/size.width);
                *dst++=pixel[3];*dst++=pixel[2];*dst++=pixel[1];*dst++=255;
            }
        }
        memory.unmapMemory();
        auto [result,i]=swap.acquireNextImage(1000000000,*acquired);
        if(result==vk::Result::eTimeout || result==vk::Result::eNotReady) return;
        vr::CommandBuffers list(d.device,vk::CommandBufferAllocateInfo(*pool,vk::CommandBufferLevel::ePrimary,1));
        auto& cmd=list[0];
        cmd.begin({});
        vk::ImageMemoryBarrier b({},Access::eTransferWrite,Layout::eUndefined,Layout::eTransferDstOptimal,
            VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,images.at(i),vk::ImageSubresourceRange(color,0,1,0,1));
        cmd.pipelineBarrier(Stage::eTopOfPipe,Stage::eTransfer,{},{},{},b);
        vk::BufferImageCopy region(0,0,0,vk::ImageSubresourceLayers(color,0,0,1),{},{size.width,size.height,1});
        cmd.copyBufferToImage(*buffer,images[i],Layout::eTransferDstOptimal,region);
        b.setSrcAccessMask(Access::eTransferWrite).setDstAccessMask({})
         .setOldLayout(Layout::eTransferDstOptimal).setNewLayout(Layout::ePresentSrcKHR);
        cmd.pipelineBarrier(Stage::eTransfer,Stage::eBottomOfPipe,{},{},{},b);
        cmd.end();
        vk::PipelineStageFlags stage=Stage::eTransfer;
        vk::SubmitInfo submit;
        submit.setWaitSemaphores(*acquired).setWaitDstStageMask(stage).setCommandBuffers(*cmd)
              .setSignalSemaphores(*ready[i]);
        vr::Fence fence(d.device,vk::FenceCreateInfo{});
        d.queue.submit(submit,*fence);
        if(d.device.waitForFences(*fence,true,UINT64_MAX)!=vk::Result::eSuccess)
            throw std::runtime_error("Vulkan presentation transfer failed");
        // The presentation engine owns this semaphore until image i is reacquired.
        vk::PresentInfoKHR present;
        present.setSwapchains(*swap).setImageIndices(i).setWaitSemaphores(*ready[i]);
        auto status=d.queue.presentKHR(present);
        if(std::getenv("NOVA_TRACE_FIFO")) std::fprintf(stderr,"vulkan present\n");
        if(status==vk::Result::eSuboptimalKHR || result==vk::Result::eSuboptimalKHR) rebuild();
    }
    ~Win32Swapchain() { try {d.device.waitIdle();} catch(...) {} }
};
