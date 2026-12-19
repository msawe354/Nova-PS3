#include "loader/self/SELFMetadata.hpp"
#include <array>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>

namespace nova {
namespace {
using Bytes=std::span<const uint8_t>;
using Buffer=std::vector<uint8_t>;
void check_status(NTSTATUS value) {
    if(value<0) throw std::runtime_error("CNG failure");
}
struct Crypto {
    BCRYPT_ALG_HANDLE alg{};
    BCRYPT_KEY_HANDLE key{};
    ~Crypto() {
        if(key) BCryptDestroyKey(key);
        if(alg) BCryptCloseAlgorithmProvider(alg,0);
    }
    void aes(Bytes secret,bool cbc) {
        check_status(BCryptOpenAlgorithmProvider(&alg,BCRYPT_AES_ALGORITHM,nullptr,0));
        auto mode=cbc?BCRYPT_CHAIN_MODE_CBC:BCRYPT_CHAIN_MODE_ECB;
        check_status(BCryptSetProperty(alg,BCRYPT_CHAINING_MODE,reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(mode)),sizeof(BCRYPT_CHAIN_MODE_CBC),0));
        check_status(BCryptGenerateSymmetricKey(alg,&key,nullptr,0,const_cast<PUCHAR>(secret.data()),secret.size(),0));
    }
};
void ctr(std::span<uint8_t> data,Bytes key,Bytes iv) {
    Crypto aes;
    aes.aes(key,false);
    Buffer counter(iv.begin(),iv.end()),stream(65536);
    while(!data.empty()) {
        size_t n=std::min(data.size(),stream.size());
        ULONG full=(n+15)&~15u,done=0;
        for(size_t i=0;i<full;i+=16) {
            std::copy(counter.begin(),counter.end(),stream.begin()+i);
            for(int j=15;j>=0;--j) if(++counter[j]) break;
        }
        check_status(BCryptEncrypt(aes.key,stream.data(),full,nullptr,nullptr,0,stream.data(),full,&done,0));
        if(done!=full) throw std::runtime_error("short AES output");
        for(size_t i=0;i<n;++i) data[i]^=stream[i];
        data=data.subspan(n);
    }
}
void verify(Bytes payload,Bytes tag) {
    Crypto h;
    check_status(BCryptOpenAlgorithmProvider(&h.alg,BCRYPT_SHA1_ALGORITHM,nullptr,BCRYPT_ALG_HANDLE_HMAC_FLAG));
    std::array<uint8_t,20> digest{};
    BCRYPT_HASH_HANDLE hash{};
    check_status(BCryptCreateHash(h.alg,&hash,nullptr,0,const_cast<PUCHAR>(tag.data()+32),64,0));
    auto status=BCryptHashData(hash,const_cast<PUCHAR>(payload.data()),payload.size(),0);
    if(status>=0) status=BCryptFinishHash(hash,digest.data(),digest.size(),0);
    BCryptDestroyHash(hash);
    check_status(status);
    if(!std::equal(digest.begin(),digest.end(),tag.begin()))
        throw std::runtime_error("SELF segment HMAC mismatch");
}
}

Buffer decode_app(const Self& self,Bytes profile) {
    using U=uint64_t;
    U header=self.get(16),offset=32+self.get(12,4);
    if(profile.size()!=48 || self.get(8,2)!=1 || self.compressed ||
       offset>header || header-offset<96 || header>4*1024*1024)
        throw std::runtime_error("unsupported APP profile or header");
    Buffer raw(self.bytes.begin(),self.bytes.end());
    Buffer info(64),iv(profile.begin()+32,profile.end());
    Crypto aes;
    aes.aes(profile.first(32),true);
    ULONG done=0;
    check_status(BCryptDecrypt(aes.key,raw.data()+offset,64,nullptr,iv.data(),16,info.data(),64,&done,0));
    if(done!=64) throw std::runtime_error("short APP metadata");
    for(unsigned i=16;i<32;i++) if(info[i]||info[i+32]) throw std::runtime_error("APP profile mismatch");
    auto meta=std::span(raw).subspan(offset+64,header-offset-64);
    ctr(meta,Bytes(info).first(16),Bytes(info).subspan(32,16));
    auto field=[&](size_t p,unsigned len=4) {
        if(p>meta.size() || len>meta.size()-p) throw std::runtime_error("metadata bounds");
        U value=0;
        while(len--) value=value*256+meta[p++];
        return value;
    };
    U count=field(12), slots=field(16);
    if(count>256 || 32+48*count+slots*16>meta.size()) throw std::runtime_error("SELF metadata sizes");
    auto slot=[&](U i,U n=1) {
        if(i>slots || n>slots-i) throw std::runtime_error("invalid metadata index");
        return Bytes(meta).subspan(32+count*48+i*16,16*n);
    };
    unsigned decoded=0;
    for(U i=0;i<self.count;i++) {
        U s=self.table+i*32,p=self.ph+i*56;
        U src=self.get(s),len=self.get(s+8);
        if(self.get(p,4)!=1 || !len || !self.get(s+28,4)) continue;
        bool found=false;
        for(U j=0;j<count;j++) {
            U h=32+j*48;
            if(field(h+16)!=2 || field(h+20)!=i) continue;
            if(found || src!=field(h,8) || len!=field(h+8,8) || len!=self.get(p+32) ||
                field(h+24)!=2 || field(h+32)!=3 || field(h+44)!=1)
                throw std::runtime_error("SELF section mismatch");
            auto data=std::span(raw).subspan(src,len);
            ctr(data,slot(field(h+36)),slot(field(h+40)));
            verify(data,slot(field(h+28),6));
            std::fill_n(raw.begin()+s+28,4,0);
            found=true;
            ++decoded;
        }
        if(!found) throw std::runtime_error("missing SELF section");
    }
    if(decoded!=self.encrypted) throw std::runtime_error("incomplete SELF");
    return Self(raw).unpack();
}
}
#endif
