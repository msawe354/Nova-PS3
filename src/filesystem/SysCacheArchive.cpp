#include "filesystem/SysCacheArchive.hpp"
#include "filesystem/DurableReplace.hpp"
#include "filesystem/VFSFileTable.hpp"
#include <limits>
#include <stdexcept>

namespace nova {
namespace fs=std::filesystem;
namespace {
constexpr std::string_view magic="NVSCACHE1";
constexpr uint32_t max_entries=4096;
[[noreturn]] void malformed() {throw std::runtime_error("Invalid NOVA system cache archive.");}
uint64_t get(std::istream& in,unsigned bytes) {
    uint64_t value=0;
    while(bytes--) {
        auto ch=in.get();
        if(ch==std::char_traits<char>::eof()) malformed();
        value=(value<<8)|uint64_t(ch);
    }
    return value;
}
void put(std::ostream& out,uint64_t value,unsigned bytes) {
    while(bytes) out.put(char(value>>(8*--bytes)));
}
std::string get_text(std::istream& in,uint32_t maximum) {
    auto length=get(in,4);
    if(length>maximum) malformed();
    std::string text(length,'\0');
    if(length && !in.read(text.data(),length)) malformed();
    return text;
}
void put_text(std::ostream& out,std::string_view text) {
    put(out,text.size(),4);
    out.write(text.data(),text.size());
}
std::time_t get_time(std::istream& in) {
    auto value=get(in,8);
    if(value>uint64_t(std::numeric_limits<std::time_t>::max())) malformed();
    return std::time_t(value);
}
void put_time(std::ostream& out,std::time_t value) {put(out,value<0?0:uint64_t(value),8);}
std::string parent(std::string_view path) {return std::string(path.substr(0,path.rfind('/')));}
}

struct SysCacheArchive::Backing {
    fs::path path_,lock_,staging_;
    bool synced_{};
    explicit Backing(const fs::path& path);
    ~Backing();
    void checkpoint(DiscFileTable& table);
    void write_snapshot(const DiscFileTable& table,bool durable) const;
};
SysCacheArchive::Backing::Backing(const fs::path& path):path_(path),lock_(path) {
    lock_+=".lock";
    staging_=lock_/"snapshot.tmp";
    // The caller chooses the path. Use an exclusive sibling directory so
    // concurrent NOVA processes cannot read/overwrite the same snapshot.
    if(!fs::create_directory(lock_))
        throw std::runtime_error("NOVA system cache is already in use (.lock exists).");
}
SysCacheArchive::Backing::~Backing() {
    std::error_code ignored;
    fs::remove(staging_,ignored);
    fs::remove(lock_,ignored);
}
SysCacheArchive::SysCacheArchive(const fs::path& path):backing_(std::make_shared<Backing>(path)) {}
SysCacheArchive::~SysCacheArchive()=default;
void SysCacheArchive::load(DiscFileTable& table) const {
    const auto& path_=backing_->path_;
    table.checkpoint_cache={};
    auto bind=[&]{
        // The guest holds no host path or ownership of the archive's exclusive lease.
        table.checkpoint_cache=[weak=std::weak_ptr<Backing>(backing_)](DiscFileTable& t){
            auto live=weak.lock();
            if(!live) throw std::runtime_error("NOVA cache checkpoint lease expired.");
            live->checkpoint(t);
        };
    };
    std::error_code error;
    auto status=fs::symlink_status(path_,error);
    if(status.type()==fs::file_type::not_found) {bind();return;}
    if(error || !fs::is_regular_file(status))
        throw std::runtime_error("NOVA system cache path must be a regular file.");
    std::ifstream in(path_,std::ios::binary);
    if(!in) throw std::runtime_error("Cannot read NOVA system cache.");
    std::array<char,magic.size()> header{};
    if(!in.read(header.data(),header.size()) || std::string_view(header.data(),header.size())!=magic)
        malformed();
    auto id=get_text(in,31);
    if(id.find('\0')!=id.npos) malformed();
    auto root_time=get_time(in);
    auto dir_count=get(in,4),file_count=get(in,4);
    if(dir_count>=max_entries || file_count>max_entries) malformed();
    table.directories.emplace(DiscFileTable::cache_root,DiscFileTable::Directory{0777,root_time});
    for(uint64_t i=0;i<dir_count;++i) {
        auto key=get_text(in,1024);
        auto mode=get(in,4);
        auto modified=get_time(in);
        if(!DiscFileTable::cache_path(key) || mode>0777 || !table.directories.contains(parent(key)) ||
           !table.directories.emplace(key,DiscFileTable::Directory{uint32_t(mode),modified}).second)
            malformed();
    }
    uint64_t remaining=DiscFileTable::capacity;
    for(uint64_t i=0;i<file_count;++i) {
        auto key=get_text(in,1024);
        auto size=get(in,8);
        auto modified=get_time(in);
        if(!DiscFileTable::cache_path(key) || size>remaining || table.files.contains(key) ||
           table.directories.contains(key) || !table.directories.contains(parent(key))) malformed();
        auto buffer=std::make_shared<DiscFileTable::Buffer>();
        buffer->cache=true;
        buffer->modified=modified;
        buffer->resize(size);
        if(size && !in.read(reinterpret_cast<char*>(buffer->data()),size)) malformed();
        remaining-=size;
        table.files.emplace(std::move(key),std::move(buffer));
    }
    if(in.peek()!=std::char_traits<char>::eof() || in.bad()) malformed();
    table.cache_id=std::move(id);
    bind();
}
void SysCacheArchive::save(const DiscFileTable& table) const {
    if(!table.cache_dirty || !table.cache_id) return;
    backing_->synced_=false;
    backing_->write_snapshot(table,false);
}
void SysCacheArchive::Backing::checkpoint(DiscFileTable& table) {
    if(!table.cache_id) throw std::runtime_error("No mounted NOVA system cache.");
    if(synced_ && !table.cache_dirty) return;
    write_snapshot(table,true);
    table.cache_dirty=false;
    synced_=true;
}
void SysCacheArchive::Backing::write_snapshot(const DiscFileTable& table,bool durable) const {
    std::ofstream out(staging_,std::ios::binary|std::ios::trunc);
    if(!out) throw std::runtime_error("Cannot write NOVA system cache.");
    out.write(magic.data(),magic.size());
    put_text(out,*table.cache_id);
    put_time(out,table.directories.at(std::string(DiscFileTable::cache_root)).modified);
    uint32_t dir_count=0,file_count=0;
    for(const auto& [key,value]:table.directories) dir_count+=key.starts_with(DiscFileTable::cache_prefix);
    for(const auto& [key,value]:table.files) file_count+=value->cache;
    put(out,dir_count,4);
    put(out,file_count,4);
    for(const auto& [key,value]:table.directories) if(key.starts_with(DiscFileTable::cache_prefix)) {
        put_text(out,key);
        put(out,value.mode,4);
        put_time(out,value.modified);
    }
    for(const auto& [key,value]:table.files) if(value->cache) {
        put_text(out,key);
        put(out,value->size(),8);
        put_time(out,value->modified);
        if(!value->empty()) out.write(reinterpret_cast<const char*>(value->data()),value->size());
    }
    out.close();
    if(!out) throw std::runtime_error("Cannot finish writing NOVA system cache.");
    // Same filesystem; replace only after every byte is written and closed.
    if(durable) durable_replace(staging_,path_);
    else fs::rename(staging_,path_);
}
}
