#include <memory>
#include "hle/media/HostVideoModule.hpp"
#ifdef NOVA_NATIVE_VDEC
#include "hle/media/NativeVdecSession.hpp"
#endif
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#endif
namespace nova {
#ifdef _WIN32
namespace {
struct Decoder:HostVideoModule {
    IMFTransform* transform{};
    bool com{},mf{};
    ~Decoder() {
        if(transform) transform->Release();
        if(mf) MFShutdown();
        if(com) CoUninitialize();
    }
};
}
#endif
std::shared_ptr<HostVideoModule> create_decoder(unsigned index) {
#ifdef NOVA_NATIVE_VDEC
    if(index>1)throw std::invalid_argument("unknown native video codec");
    return std::make_shared<media::NativeVideoModule>(index?media::VideoCodec::AvcAnnexB:media::VideoCodec::Mpeg2);
#elif defined(_WIN32)
    auto decoder=std::make_shared<Decoder>();
    auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    decoder->com=SUCCEEDED(hr);
    if(!decoder->com && hr!=RPC_E_CHANGED_MODE) throw std::runtime_error("COM initialization failed");
    decoder->mf=SUCCEEDED(MFStartup(MF_VERSION,MFSTARTUP_LITE));
    if(!decoder->mf) throw std::runtime_error("Media Foundation startup failed");
    MFT_REGISTER_TYPE_INFO input{MFMediaType_Video,index?MFVideoFormat_H264:MFVideoFormat_MPEG2};
    IMFActivate** list=nullptr;
    UINT32 size=0;
    if(SUCCEEDED(MFTEnumEx(MFT_CATEGORY_VIDEO_DECODER,MFT_ENUM_FLAG_SYNCMFT |
        MFT_ENUM_FLAG_SORTANDFILTER,&input,nullptr,&list,&size))) {
        for(unsigned i=0;i<size;++i) {
            if(!decoder->transform)
                list[i]->ActivateObject(IID_PPV_ARGS(&decoder->transform));
            list[i]->Release();
        }
        CoTaskMemFree(list);
    }
    if(decoder->transform) return decoder;
#endif
    throw std::runtime_error(index?"H.264 decoder unavailable":"MPEG-2 decoder unavailable");
}
}
