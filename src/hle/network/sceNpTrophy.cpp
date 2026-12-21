#include "hle/HLEModule.hpp"
#include <algorithm>
#include "storage/trophies/TrophyDatabase.hpp"
#include "filesystem/devices/DevBDVD.hpp"

namespace nova {
namespace {
constexpr uint32_t inactive=0x80022902,invalid=0x80022906,unknown=0x8002290a,
                   bad_handle=0x80022911,aborted=0x80022910,busy=0x80022912;
bool writable(Ppu& p,uint64_t addr,unsigned size) {
    return addr && addr<=UINT32_MAX-size && !(addr&3) && p.pages.allows(addr,size,MemoryManager::Write);
}
uint32_t create_context(Ppu& p,TrophyDatabase& db) {
    auto& r=p.gpr;
    if(!writable(p,r[3],4) || !r[4] || !r[5] || r[6] ||
       !p.pages.allows(r[4],12,MemoryManager::Read) ||
       !p.pages.allows(r[5],160,MemoryManager::Read)) return invalid;
    auto ptr=p.memory.data()+p.translate(r[4],12,MemoryManager::Read);
    std::string key(reinterpret_cast<char*>(ptr),9);
    if(ptr[9] || ptr[10]>99 || !std::ranges::all_of(key,[](char c) {
        return (c>='A' && c<='Z') || (c>='0' && c<='9');
    })) return 0x80022918;
    key+='_';key+=char('0'+ptr[10]/10);key+=char('0'+ptr[10]%10);
    if(db.contexts.size()>=16 || db.sets.size()>=128) return 0x80022907;
    if(!db.sets.contains(key)) {
        if(!p.sysutil.disc) return 0x8002291b;
        try {
            auto path=p.sysutil.disc->resolve("/dev_bdvd/PS3_GAME/TROPDIR/"+key+"/TROPHY.TRP");
            auto length=std::filesystem::file_size(path);
            if(!length || length>64u<<20) return 0x8002290b;
            std::vector<uint8_t> bytes(length);
            if(!std::ifstream(path,std::ios::binary).read(reinterpret_cast<char*>(bytes.data()),length))
                return 0x8002291a;
            db.sets.emplace(key,TrophyDatabase::parse(bytes));
        } catch(const std::filesystem::filesystem_error&) {return 0x8002291b;}
          catch(const std::invalid_argument&) {return 0x8002290b;}
    }
    auto& serial=p.sysutil.trophy.serial;
    do {++serial;} while(!serial || db.contexts.contains(serial));
    db.contexts[serial]=key;p.store(r[3],serial);
    return 0;
}
void notify(Ppu& p,TrophyDatabase& db) {
    auto& job=*db.current;
    auto& set=db.sets.at(db.contexts.at(job.context));
    auto entry=p.load(job.cb);
    p.fetch(entry);
    p.gpr[2]=p.load(job.cb+4);
    p.gpr[3]=job.context;
    p.gpr[4]=job.stage;
    p.gpr[5]=job.stage>=6?set.count:0;
    p.gpr[6]=set.count;p.gpr[7]=job.data;
    p.lr=trophy_return_pc;p.pc=entry;
}
uint32_t service(Ppu& p,unsigned id) {
    auto& t=p.sysutil.trophy;
    if(!t.initialized || !t.loaded) return inactive;
    auto& db=*t.db;
    auto& r=p.gpr;
    if(id==0xe3bf9a28) return create_context(p,db);
    uint32_t handle=id==0x48bd97c7?r[3]:r[4];
    auto valid=[&] {return handle && std::ranges::find(t.handles,handle)!=t.handles.end();};
    if(id==0x48bd97c7) {
        if(!valid()) return bad_handle;
        db.aborted.insert(handle);return 0;
    }
    auto ctx=db.contexts.find(uint32_t(r[3]));
    if(ctx==db.contexts.end()) return unknown;
    if(id==0x3741ecc7) {
        if(db.current && db.current->context==ctx->first) return busy;
        db.contexts.erase(ctx);return 0;
    }
    if(!valid()) return bad_handle;
    if(db.aborted.contains(handle)) return aborted;
    auto& set=db.sets.at(ctx->second);
    if(id==0x370136fe) {
        if(!writable(p,r[5],8) || r[6]) return invalid;
        auto size=set.installed?0:set.bytes;
        p.store(r[5],size>>32);p.store(r[5]+4,size);return 0;
    }
    if(id==0x1197b52c) {
        if(db.current) return busy;
        if(r[7]>1 || !r[5] || (r[5]&3) || !p.pages.allows(r[5],8,MemoryManager::Read) ||
           !p.pages.allows(p.load(r[5]),4,MemoryManager::Execute)) return invalid;
        db.current=TrophyDatabase::Registration{p.id,ctx->first,handle,uint32_t(r[5]),uint32_t(r[6]),
            set.installed?3u:1u,p.lr,p.gpr[2],p.gpr[1]};
        notify(p,db);
        return 0;
    }
    if(!set.installed) return 0x80022904;
    if(id==0xb3ac3478) {
        if(!writable(p,r[5],16) || !writable(p,r[6],4)) return invalid;
        for(unsigned i=0;i<4;i++) {
            uint32_t bits=0;
            for(unsigned j=0;j<32;j++) if(set.earned[i*32+j]) bits|=1u<<j;
            p.store(r[5]+4*i,bits);
        }
        p.store(r[6],set.count);return 0;
    }
    if(!writable(p,r[6],4)) return invalid;
    auto index=r[5];
    if(index>=set.count) return 0x8002292c;
    if(set.grade[index]=='P') return 0x80022914;
    if(set.earned[index]) return 0x80022915;
    set.earned.set(index);
    int platinum=set.parent[index];
    if(platinum>=0) {
        for(unsigned j=0;j<set.count;j++)
            if(set.parent[j]==platinum && !set.earned[j]) {platinum=-1;break;}
        if(platinum>=0) set.earned.set(platinum);
    }
    p.store(r[6],uint32_t(platinum));
    return 0;
}
template<unsigned Id> void dispatch(Ppu& p) {
    auto pc=p.pc;
    auto result=service(p,Id);
    if(p.pc==pc) p.gpr[3]=result;
}
uint32_t perform(Ppu& p,unsigned op) {
    auto& t=p.sysutil.trophy;
    auto& r=p.gpr;
    if(!t.loaded) return inactive;
    if(op==0) {
        if(t.initialized) return 0x80022901;
        if(r[6] || (r[3]==0)!=(r[4]==0) ||
           (r[4] && !p.pages.allows(r[3],r[4],MemoryManager::Write))) return invalid;
        if(!t.db) t.db=std::make_shared<TrophyDatabase>();
        t.initialized=true;
        return 0;
    }
    if(!t.initialized) return inactive;
    if(op==1) {
        if(!t.db->contexts.empty() || std::ranges::any_of(t.handles,[](auto id){return id!=0;})) return busy;
        t.initialized=false;
        return 0;
    }
    if(op==2) {
        if(!r[3] || !p.pages.allows(r[3],4,MemoryManager::Write)) return invalid;
        auto slot=std::ranges::find(t.handles,0u);
        if(slot==t.handles.end()) return 0x80022911;
        do { ++t.serial; } while(!t.serial || std::ranges::find(t.handles,t.serial)!=t.handles.end());
        *slot=t.serial;
        p.store(r[3],t.serial);
        return 0;
    }
    auto slot=std::ranges::find(t.handles,r[3]);
    if(!r[3] || slot==t.handles.end()) return bad_handle;
    if(t.db->current && t.db->current->handle==r[3]) return busy;
    t.db->aborted.erase(*slot);
    *slot=0;
    return 0;
}
template<unsigned Op> void invoke(Ppu& p) {p.gpr[3]=perform(p,Op);}
}
void resume_trophy(Ppu& p) {
    auto& db=p.sysutil.trophy.db;
    if(!db || !db->current || db->current->thread!=p.id)
        throw std::runtime_error("unexpected trophy callback return");
    auto& job=*db->current;
    uint32_t error=db->aborted.contains(job.handle)?aborted:int32_t(p.gpr[3])<0?0x8002290f:0;
    if(!error && job.stage<8) {
        job.stage=job.stage==1?5:job.stage==3?8:job.stage+1;
        notify(p,*db);
        return;
    }
    if(!error) db->sets.at(db->contexts.at(job.context)).installed=true;
    p.gpr[1]=job.sp;p.gpr[2]=job.toc;p.gpr[3]=error;
    p.pc=job.lr&~3ull;p.lr=job.lr;
    db->current.reset();
}
HostCall trophy_function(uint32_t nid) {
    switch(nid) {
    case 0xe3bf9a28:return dispatch<0xe3bf9a28>;
    case 0x3741ecc7:return dispatch<0x3741ecc7>;
    case 0x370136fe:return dispatch<0x370136fe>;
    case 0x48bd97c7:return dispatch<0x48bd97c7>;
    case 0x1197b52c:return dispatch<0x1197b52c>;
    case 0xb3ac3478:return dispatch<0xb3ac3478>;
    case 0x8ceedd21:return dispatch<0x8ceedd21>;
    case 0x39567781: return invoke<0>;
    case 0xa7fabf4d: return invoke<1>;
    case 0x1c25470d: return invoke<2>;
    case 0x623cd2dc: return invoke<3>;
    default: return nullptr;
    }
}
}
