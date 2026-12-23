#include "hle/HLEModule.hpp"
#include "filesystem/VFSFileTable.hpp"
#include "memory/GuestSpan.hpp"
#include "filesystem/devices/DevBDVD.hpp"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <optional>

namespace nova {
constexpr auto cache_root=DiscFileTable::cache_root;
static std::time_t disc_time(const std::filesystem::path& file) {
    using namespace std::chrono;
    return system_clock::to_time_t(file_clock::to_sys(std::filesystem::last_write_time(file)));
}

// Packed guest sysFSStat: validate all guest mappings first, then scatter
// the exact ABI bytes. Neither 32-bit fields nor 64-bit fields need alignment.
using StatOutput=GuestSpan<MemoryManager::Write>;
static void write_stat(Ppu& p,const StatOutput& out,bool dir,bool cache,uint64_t size,
                       std::time_t modified,uint32_t permissions=0777) {
    std::array<uint8_t,52> record{}; // uid and gid are zero
    auto put=[&](size_t offset,auto value) {
        if constexpr(std::endian::native==std::endian::little) value=std::byteswap(value);
        std::memcpy(record.data()+offset,&value,sizeof(value));
    };
    put(0,uint32_t((dir?0040000:0100000) | (dir?(cache?permissions:0555):(cache?0666:0444))));
    // Disc images only provide one timestamp in the mounted representation.
    for(unsigned offset:{12,20,28}) put(offset,uint64_t(modified));
    put(36,size);
    put(44,uint64_t(cache?4096:2048));
    size_t offset=0;
    out.write(p,[&](auto part) {
        std::memcpy(part.data(),record.data()+offset,part.size());
        offset+=part.size();
        return true;
    });
}
static void mount_cache(Ppu& p) try {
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
    table->cache_mounted=true;
    std::memcpy(p.memory.data()+dst,cache_root.data(),cache_root.size()+1);
    p.gpr[3]=reuse?1:0;
} catch(const std::out_of_range&) {p.gpr[3]=0x8002bc03;}
HostCall cache_function(uint32_t id) {
    if(id==0x744c1544) return [](Ppu& p) {
        auto& table=p.sysutil.files;
        if(!table || !table->cache_mounted) {p.gpr[3]=0x8002bc04;return;}
        table->clear_cache(); p.gpr[3]=0;
    };
    if(id==0x1e7bff94) return mount_cache;
    return nullptr;
}
// A positioned read shares the file data and the host stream, but not the guest
// cursor. stream_pos is the actual buffered-stream position, not a second fd.
static uint32_t read_file(Ppu& p,uint64_t fd,uint64_t dst_addr,uint64_t requested,
                          uint64_t count_addr,std::optional<uint64_t> offset) {
    constexpr uint32_t fault=0x8001000d,badfd=0x8001002a,io=0x8001002b;
    auto& table=p.sysutil.files;
    if(!table || fd<3 || fd-3>=table->slots.size()) return badfd;
    auto& file=table->slots[fd-3];
    if((!file.stream.is_open() && !file.buffer) || (file.buffer && (file.flags&3)==1)) return badfd;
    const uint64_t size=file.buffer?file.buffer->size():file.size;
    const uint64_t pos=offset.value_or(file.pos);
    const uint64_t n=pos<size?std::min(requested,size-pos):0;

    // Validate both outputs before touching the stream or guest data. The
    // eight-byte count, like the payload, can straddle different RAM mappings.
    std::optional<GuestSpan<MemoryManager::Write>> dst,count;
    try {
        if(count_addr) count.emplace(p,count_addr,8);
        if(n) dst.emplace(p,dst_addr,n);
    } catch(const std::out_of_range&) {return fault;}
    if(n) {
        if(!file.buffer && file.stream_pos!=pos) {
            file.stream.clear();
            if(!file.stream.seekg(static_cast<std::streamoff>(pos))) {file.stream_pos.reset();return io;}
        }
        auto cursor=pos;
        if(!dst->write(p,[&](auto part){
            if(file.buffer) std::memcpy(part.data(),file.buffer->data()+cursor,part.size());
            else if(!file.stream.read(reinterpret_cast<char*>(part.data()),part.size())) return false;
            cursor+=part.size();
            return true;
        })) {
            if(!file.buffer) file.stream_pos.reset();
            return io;
        }
        if(!file.buffer) file.stream_pos=cursor;
        if(!offset) file.pos=cursor;
    }
    if(count) {
        uint64_t word=n;
        if constexpr(std::endian::native==std::endian::little) word=std::byteswap(word);
        const auto* bytes=reinterpret_cast<const uint8_t*>(&word);
        count->write(p,[&](auto part){
            std::memcpy(part.data(),bytes,part.size());
            bytes+=part.size();
            return true;
        });
    }
    return 0;
}
uint32_t disc_call(Ppu& p,uint32_t op) {
    constexpr uint32_t fault=0x8001000d,missing=0x80010006,invalid=0x80010002,
                       badfd=0x8001002a,io=0x8001002b;
    auto& s=p.sysutil;
    auto a=p.gpr[3],b=p.gpr[4],c=p.gpr[5],d=p.gpr[6];
    if(op==802) return read_file(p,a,b,c,d,std::nullopt);
    // Resize a guest-owned VFS buffer. Existing descriptors keep independent
    // offsets; their subsequent read/stat/append observes the new shared size.
    auto resize_file=[&](DiscFileTable::Buffer& file,uint64_t size)->uint32_t {
        if(size==file.size()) return 0;
        if(size>DiscFileTable::capacity ||
           (size>file.size() && size-file.size()>s.files->free_bytes())) return 0x80010023;
        file.resize(static_cast<size_t>(size));
        file.modified=std::time(nullptr);
        if(file.cache) s.files->cache_dirty=true;
        return 0;
    };
    auto writable=[&](uint64_t addr,uint64_t n){
        if(!addr) return false;
        try {p.translate(addr,n,MemoryManager::Write);return true;}
        catch(const std::out_of_range&) {return false;}
    };
    auto result=[&](uint64_t n){ if(d) {p.store(d,n>>32); p.store(d+4,n);} };
    const auto guest_path=[&](uint64_t addr,std::string& path)->uint32_t {
        if(!addr) return fault;
        for(;;++addr) {
            uint64_t offset;
            try { offset=p.translate(addr,1,MemoryManager::Read); }
            catch(const std::out_of_range&) { return fault; }
            if(!p.memory[offset]) break;
            if(path.size()>=1024) return invalid;
            path+=char(p.memory[offset]);
        }
        return 0;
    };
    if(op==812) {
        std::string from,to;
        if(auto rc=guest_path(a,from)) return rc;
        if(auto rc=guest_path(b,to)) return rc;
        if(!s.files && (from=="/dev_bdvd" || from.starts_with("/dev_bdvd/") ||
                        to=="/dev_bdvd" || to.starts_with("/dev_bdvd/"))) return 0x80010026;
        return s.files?s.files->rename_virtual(from,to):missing;
    }
    std::optional<StatOutput> stat_out;
    if(op==808 || op==809) {
        try {stat_out.emplace(p,b,52);}
        catch(const std::out_of_range&) {return fault;}
    }
    if(op==801 || op==805 || op==808 || op==811 || op==813 || op==814 || op==831 || op==840) {
        if(op==801 && !writable(c,4)) return fault;
        std::string path;
        if(auto rc=guest_path(a,path)) return rc;
        if(op!=801 && op!=831 && path.ends_with('/')) path.pop_back();
        if((path==cache_root || path.starts_with(DiscFileTable::cache_prefix)) &&
           (!s.files || !s.files->cache_mounted)) return missing;
        if(op==831) {
            if(path=="/dev_bdvd" || path.starts_with("/dev_bdvd/")) return 0x80010026;
            if(!s.files) return missing;
            if(s.files->directories.contains(path)) return 0x80010012;
            if(!s.files->writable_path(path)) return missing;
            auto file=s.files->files.find(path);
            if(file==s.files->files.end()) return missing;
            return resize_file(*file->second,b);
        }
        if(op==840) {
            if(!writable(b,4) || !writable(c,8)) return fault;
            if(path!="/dev_hdd0" && path!="/dev_hdd1" &&
               (!s.files || (!s.files->directories.contains(path) && !s.files->files.contains(path)))) return missing;
            auto space=s.files?s.files->free_bytes():DiscFileTable::capacity;
            p.store(b,4096);p.store(c,0);p.store(c+4,space/4096);
            return 0;
        }
        if(op==813 || op==814) {
            if(path=="/dev_bdvd" || path.starts_with("/dev_bdvd/")) return 0x80010026;
            if(!s.files || !s.files->writable_path(path)) return missing;
            auto& table=*s.files;
            if(op==813) {
                if(!table.directories.contains(path)) return missing;
                auto prefix=path+"/";
                auto nonempty=[&](auto& entries) {
                    auto i=entries.lower_bound(prefix);
                    return i!=entries.end() && i->first.starts_with(prefix);
                };
                if(nonempty(table.files) || nonempty(table.directories)) return 0x80010036;
                table.directories.erase(path);
            } else {
                auto entry=table.files.find(path);
                if(entry==table.files.end()) return missing;
                if(entry->second.use_count()>1) return 0x8001000a;
                table.files.erase(entry);
            }
            auto parent=table.directories.find(path.substr(0,path.rfind('/')));
            if(parent!=table.directories.end()) parent->second.modified=std::time(nullptr);
            if(path.starts_with(DiscFileTable::cache_prefix)) table.cache_dirty=true;
            return 0;
        }
        if(op==805) {
            if(!writable(b,4)) return fault;
            if(!s.files) s.files=std::make_shared<DiscFileTable>();
            auto& table=*s.files;
            auto slot=std::find_if(table.slots.begin(),table.slots.end(),[](auto& f){
                return !f.stream.is_open() && !f.buffer && !f.entries;
            });
            if(slot==table.slots.end()) return 0x8001002c;
            DiscFileTable::File::Entries names={{".",true},{"..",true}};
            if(table.directories.contains(path)) {
                auto prefix=path+"/";
                auto append=[&](auto& entries,bool dir) {
                    for(auto& [name,value]:entries) if(name.starts_with(prefix)) {
                        auto leaf=name.substr(prefix.size());
                        if(!leaf.contains('/') && leaf.size()<=255) names.emplace_back(leaf,dir);
                    }
                };
                append(table.directories,true);append(table.files,false);
            } else if(s.disc) {
                try {
                    auto dir=s.disc->resolve(path,true);
                    if(!std::filesystem::is_directory(dir)) return invalid;
                    for(auto& entry:std::filesystem::directory_iterator(dir)) {
                        if(entry.is_symlink() || (!entry.is_regular_file() && !entry.is_directory())) continue;
                        auto name=entry.path().filename().string();
                        if(name.size()>255 || names.size()>=16384) return invalid;
                        names.emplace_back(name,entry.is_directory());
                    }
                } catch(const std::filesystem::filesystem_error&) {return missing;}
                  catch(const std::invalid_argument&) {return missing;}
            } else return missing;
            std::sort(names.begin()+2,names.end());
            slot->entries=std::move(names);
            slot->cache_dir=path.starts_with("/dev_hdd1/");
            slot->pos=0;
            p.store(b,3+unsigned(slot-table.slots.begin()));
            return 0;
        }
        if(op==811) {
            if(path.starts_with("/dev_bdvd/")) return 0x80010026;
            if(!s.files) return missing;
            auto& table=*s.files;
            if(table.directories.contains(path) || table.files.contains(path)) return 0x80010014;
            if(!table.writable_path(path)) return missing;
            const auto slash=path.rfind('/');
            auto leaf=path.substr(slash+1);
            if(leaf.empty() || leaf=="." || leaf==".." || leaf.find('\\')!=leaf.npos) return invalid;
            auto parent=table.directories.find(path.substr(0,slash));
            if(parent==table.directories.end()) return missing;
            if(table.directories.size()>=4096) return 0x80010023;
            auto now=std::time(nullptr);
            table.directories.emplace(path,DiscFileTable::Directory{uint32_t(b&0777),now});
            parent->second.modified=now;
            if(path.starts_with(DiscFileTable::cache_prefix)) table.cache_dirty=true;
            return 0;
        }
        if(op==808) {
            if(s.files && s.files->directories.contains(path)) {
                auto dir=s.files->directories.at(path);
                write_stat(p,*stat_out,true,true,0,dir.modified,dir.mode);
                return 0;
            }
            if(s.files && s.files->files.contains(path)) {
                const auto& file=*s.files->files.at(path);
                write_stat(p,*stat_out,false,true,file.size(),file.modified);
                return 0;
            }
            if(!s.disc) return missing;
            try {
                const auto file=s.disc->resolve(path,true);
                const bool dir=std::filesystem::is_directory(file);
                write_stat(p,*stat_out,dir,false,dir?0:std::filesystem::file_size(file),disc_time(file));
                return 0;
            } catch(const std::filesystem::filesystem_error&) {return missing;}
              catch(const std::invalid_argument&) {return missing;}
        }
        if(!s.files) s.files=std::make_shared<DiscFileTable>();
        for(unsigned i=0;i<s.files->slots.size();++i) {
            auto& f=s.files->slots[i];
            if(f.stream.is_open() || f.buffer || f.entries) continue;
            if(s.files->writable_path(path)) {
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
                    files[path]->cache=path.starts_with("/dev_hdd1/");
                    if(files[path]->cache) s.files->cache_dirty=true;
                    parent->second.modified=std::time(nullptr);
                } else if((b&0xa00)==0xa00) return 0x80010014;
                f.buffer=files.at(path);
                if((b&0x400) && (b&3)) {
                    f.buffer->clear();
                    f.buffer->modified=std::time(nullptr);
                    if(f.buffer->cache) s.files->cache_dirty=true;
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
            f.size=uint64_t(size); f.pos=0; f.stream_pos=f.size;
            p.store(c,i+3);
            return 0;
        }
        return 0x8001002c;
    }
    if(!s.files || a<3 || a-3>=s.files->slots.size()) return badfd;
    auto& f=s.files->slots[a-3];
    if(op==806 || op==807) {
        if(!f.entries) return badfd;
        if(op==807) {f.entries.reset();return 0;}
        try {
            GuestSpan<MemoryManager::Write> count(p,c,8),entry(p,b,258);
            // Validate both outputs before changing guest memory or the cursor.
            auto copy=[&](const auto& output,const auto& data) {
                size_t offset=0;
                output.write(p,[&](auto part) {
                    std::memcpy(part.data(),data.data()+offset,part.size());
                    offset+=part.size();
                    return true;
                });
            };
            std::array<uint8_t,8> bytes{};
            if(f.pos<f.entries->size()) {
                const auto& [name,dir]=f.entries->at(f.pos);
                std::array<uint8_t,258> record{};
                record[0]=dir?1:2;record[1]=uint8_t(name.size());
                std::memcpy(record.data()+2,name.data(),name.size());
                copy(entry,record);
                bytes[6]=uint8_t(record.size()>>8);bytes[7]=uint8_t(record.size());
                ++f.pos;
            }
            copy(count,bytes);
        } catch(const std::out_of_range&) {return fault;}
        return 0;
    }
    if(!f.stream.is_open() && !f.buffer) return badfd;
    if(op==820) {
        if(!f.buffer || !(f.flags&3)) return badfd;
        if(!f.buffer->cache || !s.files->checkpoint_cache) return 0x80010037; // no durable backing
        try { s.files->checkpoint_cache(*s.files); }
        catch(const std::runtime_error&) { return io; }
        return 0;
    }
    if(op==832) {
        if(!f.buffer || !(f.flags&3)) return badfd;
        return resize_file(*f.buffer,b);
    }
    if(op==804) {
        if(f.buffer) f.buffer.reset(); else f.stream.close();
        return 0;
    }
    if(f.buffer) f.size=f.buffer->size();
    if(op==809) {
        write_stat(p,*stat_out,false,bool(f.buffer),f.size,f.buffer?f.buffer->modified:f.modified);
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
        constexpr uint64_t limit=DiscFileTable::capacity;
        if(pos>limit || c>limit-pos) return 0x80010023;
        if(c) {
            if(!b) return fault;
            std::optional<GuestSpan<MemoryManager::Read>> src;
            try {src.emplace(p,b,c);}
            catch(const std::out_of_range&) {return fault;}
            if(pos+c>f.size) {
                if(pos+c-f.size>s.files->free_bytes()) return 0x80010023;
                f.buffer->resize(pos+c);
            }
            auto dst=f.buffer->data()+pos;
            src->read(p,[&](auto chunk) {
                std::memcpy(dst,chunk.data(),chunk.size());
                dst+=chunk.size();
            });
            f.buffer->modified=std::time(nullptr);
            f.pos=pos+c;
            if(f.buffer->cache) s.files->cache_dirty=true;
        }
        result(c);return 0;
    }
    return invalid;
}
template<uint32_t Op> static void run_fs(Ppu& p) {p.gpr[3]=disc_call(p,Op);}
HostCall fs_function(uint32_t nid) {
    switch(nid) {
    case 0x718bf5f8: return run_fs<801>;
    case 0x4d5ff8e2: return run_fs<802>;
    case 0x0d5b4a14: return [](Ppu& p){ // cellFsReadWithOffset(fd, offset, dst, count, nread)
        p.gpr[3]=read_file(p,p.gpr[3],p.gpr[5],p.gpr[6],p.gpr[7],p.gpr[4]);
    };
    case 0xecdcf2ab: return run_fs<803>;
    case 0x2cb51f0d: return run_fs<804>;
    case 0x3f61245c: return run_fs<805>;
    case 0x5c74903d: return run_fs<806>;
    case 0xff42dcc3: return run_fs<807>;
    case 0x2796fdf3: return run_fs<813>;
    case 0x7f4677a8: return run_fs<814>;
    case 0xaa3b4bcd: return run_fs<840>;
    case 0x7de6dced: return run_fs<808>;
    case 0xef3efa34: return run_fs<809>;
    case 0xba901fe6: return run_fs<811>;
    case 0xf12eecc8: return run_fs<812>; // cellFsRename
    case 0xa397d042: return run_fs<818>;
    case 0x967a162b: return run_fs<820>; // cellFsFsync
    case 0xc9dc3ac5: return run_fs<831>; // cellFsTruncate
    case 0x0e2939e5: return run_fs<832>; // cellFsFtruncate
    default: return nullptr;
    }
}
}
