#include "hle/HLEModule.hpp"
#include "filesystem/devices/DevBDVD.hpp"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <optional>

namespace nova {
struct DiscFileTable {
    struct Buffer : std::vector<uint8_t> {
        std::time_t modified=std::time(nullptr);
    };
    struct File {
        std::ifstream stream;
        uint64_t size{},pos{},flags{};
        std::shared_ptr<Buffer> buffer;
        std::time_t modified{};
    };
    std::array<File,32> slots;
    std::optional<std::string> cache_id;
    std::map<std::string,std::shared_ptr<Buffer>> files;
    struct Directory { uint32_t mode; std::time_t modified; };
    std::map<std::string, Directory> directories;
    void clear_cache() {
        for(auto& f:slots) f.buffer.reset();
        files.clear();
        directories.clear();
        directories.emplace("/dev_hdd1/cache",Directory{0777,std::time(nullptr)});
    }
};
constexpr std::string_view cache_root="/dev_hdd1/cache";
static std::time_t disc_time(const std::filesystem::path& file) {
    using namespace std::chrono;
    return system_clock::to_time_t(file_clock::to_sys(std::filesystem::last_write_time(file)));
}

// Packed guest sysFSStat uses 64-bit values starting at byte 12.
static void write_stat(Ppu& p,uint64_t out,bool dir,bool cache,uint64_t size,std::time_t modified,
                       uint32_t permissions=0777) {
    auto put64=[&](unsigned offset,uint64_t value) {
        p.store(out+offset,value>>32);
        p.store(out+offset+4,value);
    };
    p.store(out,(dir?0040000:0100000) | (dir?(cache?permissions:0555):(cache?0666:0444)));
    p.store(out+4,0);
    p.store(out+8,0);
    // Disc images only provide one timestamp in the mounted representation.
    for(unsigned offset:{12,20,28}) put64(offset,modified);
    put64(36,size);
    put64(44,cache?4096:2048);
}
HostCall cache_function(uint32_t id) {
    if(id==0x744c1544) return [](Ppu& p) {
        auto& table=p.sysutil.files;
        if(!table || !table->cache_id) {p.gpr[3]=0x8002bc04;return;}
        table->clear_cache(); p.gpr[3]=0;
    };
    if(id==0x1e7bff94) return [](Ppu& p) {
        auto addr=p.gpr[3];
        if(!addr) {p.gpr[3]=0x8002bc03;return;}
        auto start=p.translate(addr,32,MemoryManager::Read);
        auto ptr=p.memory.data()+start;
        auto end=std::find(ptr,ptr+32,0);
        if(end==ptr+32) {p.gpr[3]=0x8002bc03;return;}
        std::string name(ptr,end);
        auto dst=p.translate(addr+32,cache_root.size()+1,MemoryManager::Write);
        auto& table=p.sysutil.files;
        if(!table) table=std::make_shared<DiscFileTable>();
        bool reuse=table->cache_id==name;
        if(!reuse) table->clear_cache();
        table->cache_id=name;
        std::memcpy(p.memory.data()+dst,cache_root.data(),cache_root.size()+1);
        p.gpr[3]=reuse?1:0;
    };
    return nullptr;
}
uint32_t disc_call(Ppu& p,uint32_t op) {
    constexpr uint32_t fault=0x8001000d,missing=0x80010006,invalid=0x80010002,
                       badfd=0x8001002a,io=0x8001002b;
    auto& s=p.sysutil;
    auto a=p.gpr[3],b=p.gpr[4],c=p.gpr[5],d=p.gpr[6];
    auto writable=[&](uint64_t addr,uint64_t n){return addr && p.pages.allows(addr,n,MemoryManager::Write);};
    auto result=[&](uint64_t n){ if(d) {p.store(d,n>>32); p.store(d+4,n);} };
    if((op==808 || op==809) && !writable(b,52)) return fault;
    if(op==801 || op==808 || op==811) {
        if(!a || (op==801 && !writable(c,4))) return fault;
        std::string path;
        for(;;++a) {
            uint64_t offset;
            try { offset=p.translate(a,1,MemoryManager::Read); }
            catch(const std::out_of_range&) { return fault; }
            if(!p.memory[offset]) break;
            if(path.size()>=1024) return invalid;
            path+=char(p.memory[offset]);
        }
        if(op!=801 && path.ends_with('/')) path.pop_back();
        if(op==811) {
            if(path.starts_with("/dev_bdvd/")) return 0x80010026;
            if(!s.files || !s.files->cache_id) return missing;
            auto& table=*s.files;
            if(table.directories.contains(path) || table.files.contains(path)) return 0x80010014;
            if(!path.starts_with("/dev_hdd1/cache/")) return missing;
            const auto slash=path.rfind('/');
            auto leaf=path.substr(slash+1);
            if(leaf.empty() || leaf=="." || leaf==".." || leaf.find('\\')!=leaf.npos) return invalid;
            auto parent=table.directories.find(path.substr(0,slash));
            if(parent==table.directories.end()) return missing;
            if(table.directories.size()>=4096) return 0x80010023;
            auto now=std::time(nullptr);
            table.directories.emplace(path,DiscFileTable::Directory{uint32_t(b&0777),now});
            parent->second.modified=now;
            return 0;
        }
        if(op==808) {
            if(s.files && s.files->directories.contains(path)) {
                auto dir=s.files->directories.at(path);
                write_stat(p,b,true,true,0,dir.modified,dir.mode);
                return 0;
            }
            if(s.files && s.files->files.contains(path)) {
                const auto& file=*s.files->files.at(path);
                write_stat(p,b,false,true,file.size(),file.modified);
                return 0;
            }
            if(!s.disc) return missing;
            try {
                const auto file=s.disc->resolve(path,true);
                const bool dir=std::filesystem::is_directory(file);
                write_stat(p,b,dir,false,dir?0:std::filesystem::file_size(file),disc_time(file));
                return 0;
            } catch(const std::filesystem::filesystem_error&) {return missing;}
              catch(const std::invalid_argument&) {return missing;}
        }
        if(!s.files) s.files=std::make_shared<DiscFileTable>();
        for(unsigned i=0;i<s.files->slots.size();++i) {
            auto& f=s.files->slots[i];
            if(f.stream.is_open() || f.buffer) continue;
            if(path.starts_with("/dev_hdd1/cache/")) {
                if(!s.files->cache_id) return missing;
                if(path.ends_with('/') || path.ends_with("/.") || path.ends_with("/..") ||
                   path.find('\\')!=path.npos || (b&3)==3 || (b&~0xf03ull)) return invalid;
                if(s.files->directories.contains(path)) return 0x80010012;
                auto parent=s.files->directories.find(path.substr(0,path.rfind('/')));
                if(parent==s.files->directories.end()) return missing;
                auto& files=s.files->files;
                if(!files.contains(path)) {
                    if(!(b&0x200)) return missing;
                    if(files.size()>=4096) return 0x80010023;
                    files[path]=std::make_shared<DiscFileTable::Buffer>();
                    parent->second.modified=std::time(nullptr);
                } else if((b&0xa00)==0xa00) return 0x80010014;
                f.buffer=files.at(path);
                if((b&0x400) && (b&3)) {
                    f.buffer->clear();
                    f.buffer->modified=std::time(nullptr);
                }
                f.pos=0; f.flags=b;
                p.store(c,i+3);
                return 0;
            }
            if(!s.disc || !path.starts_with("/dev_bdvd/")) return missing;
            if(b) return 0x80010026;
            try {
                auto file=s.disc->resolve(path);
                f.modified=disc_time(file);
                f.stream.open(file,std::ios::binary|std::ios::ate);
            }
            catch(const std::filesystem::filesystem_error&) {return missing;}
            catch(const std::invalid_argument&) {return invalid;}
            if(!f.stream) return missing;
            auto size=f.stream.tellg();
            if(size<0) {f.stream.close(); return io;}
            f.size=uint64_t(size); f.pos=0;
            p.store(c,i+3);
            return 0;
        }
        return 0x8001002c;
    }
    if(!s.files || a<3 || a-3>=s.files->slots.size()) return badfd;
    auto& f=s.files->slots[a-3];
    if(!f.stream.is_open() && !f.buffer) return badfd;
    if(op==804) {
        if(f.buffer) f.buffer.reset(); else f.stream.close();
        return 0;
    }
    if(f.buffer) f.size=f.buffer->size();
    if(op==809) {
        write_stat(p,b,false,bool(f.buffer),f.size,f.buffer?f.buffer->modified:f.modified);
        return 0;
    }
    if((d || op==818) && !writable(d,8)) return fault;
    if(op==818) {
        if(c>2) return invalid;
        auto base=c==0?0:c==1?f.pos:f.size;
        auto pos=base+b;
        if(pos>INT64_MAX) return invalid;
        f.pos=pos;
        result(pos);
        return 0;
    }
    if(op==803) {
        if(!f.buffer || !(f.flags&3)) return badfd;
        auto pos=f.flags&0x100?f.size:f.pos;
        constexpr uint64_t limit=64ull<<20;
        if(pos>limit || c>limit-pos) return 0x80010023;
        if(c) {
            if(!b) return fault;
            auto src=p.translate(b,c,MemoryManager::Read);
            if(pos+c>f.size) {
                uint64_t total=pos+c-f.size;
                for(auto& entry:s.files->files) total+=entry.second->size();
                if(total>limit) return 0x80010023;
                f.buffer->resize(pos+c);
            }
            std::memcpy(f.buffer->data()+pos,p.memory.data()+src,c);
            f.buffer->modified=std::time(nullptr);
            f.pos=pos+c;
        }
        result(c);return 0;
    }
    if(op!=802) return invalid;
    if(f.buffer && (f.flags&3)==1) return badfd;
    auto n=std::min(c,f.size-std::min(f.size,f.pos));
    if(n) {
        if(!b) return fault;
        uint64_t offset;
        try {offset=p.translate(b,n,MemoryManager::Write);}
        catch(const std::out_of_range&) {return fault;}
        if(f.buffer) std::memcpy(p.memory.data()+offset,f.buffer->data()+f.pos,n);
        else {
            f.stream.clear();
            if(!f.stream.seekg(f.pos).read(reinterpret_cast<char*>(p.memory.data()+offset),n)) return io;
        }
        f.pos+=n;
    }
    result(n);
    return 0;
}
template<uint32_t Op> static void run_fs(Ppu& p) {p.gpr[3]=disc_call(p,Op);}
HostCall fs_function(uint32_t nid) {
    switch(nid) {
    case 0x718bf5f8: return run_fs<801>;
    case 0x4d5ff8e2: return run_fs<802>;
    case 0xecdcf2ab: return run_fs<803>;
    case 0x2cb51f0d: return run_fs<804>;
    case 0x7de6dced: return run_fs<808>;
    case 0xef3efa34: return run_fs<809>;
    case 0xba901fe6: return run_fs<811>;
    case 0xa397d042: return run_fs<818>;
    default: return nullptr;
    }
}
}
