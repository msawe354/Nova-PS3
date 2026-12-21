#include "hle/HLEModule.hpp"
#include "rsx/fifo/FIFOParser.hpp"
#include "rsx/RSXContext.hpp"
int main() {
    constexpr auto page=nova::rsx::IoMap::page;
    nova::Ppu cpu(5*page);
    auto& r=cpu.gpr;
    auto call=[&](unsigned nid,unsigned a,unsigned b=0,unsigned c=0) {
        r[3]=a; r[4]=b; r[5]=c;
        nova::resolve_hle("cellGcmSys",nid)(cpu);
        return r[3];
    };
    r[3]=16;
    nova::resolve_hle("cellSysmodule",0x32267a31)(cpu);
    if(r[3] || call(0x63441cb4,page,page,page)) return 1;
    if(call(0x055bd74d,4)!=512 || call(0x055bd74d,513)!=768 ||
       call(0x055bd74d,5120)!=5120 || call(0x055bd74d,65537)) return 28;
    if(!call(0x63441cb4,page,0,page) || !call(0x63441cb4,0,page,page)) return 2;
    if(call(0xa114ec67,2*page,page,32) || cpu.load(32)!=0) return 3;
    if(call(0x21ac3697,2*page+44,36) || cpu.load(36)!=44) return 4;
    if(call(0x2a6fba9c,44,40) || cpu.load(40)!=2*page+44) return 5;
    if(call(0xdb23e867,0) || !call(0x2a6fba9c,44,40)) return 6;
    if(!call(0xa114ec67,page*3,page,page*5-2) || call(0xa114ec67,page*3,page,32)) return 7;
    cpu.store(0,0x41d90); cpu.store(4,0x12345678);
    cpu.store(8,0x40081d94); cpu.store(12,0x20); cpu.store(16,0x80);
    nova::rsx::State state;
    unsigned result=0;
    auto clear=[&](unsigned color,unsigned mask){result=(result&~mask)|(color&mask);};
    nova::rsx::drain(cpu,0,8,state,clear);
    nova::rsx::drain(cpu,8,20,state,clear);
    if(result!=0x12005600) return 8;
    auto video=[&](unsigned nid,unsigned a,unsigned b,unsigned c,unsigned d=0) {
        r[3]=a;r[4]=b;r[5]=c;r[6]=d;
        nova::resolve_hle("cellSysutil",nid)(cpu);
        return r[3];
    };
    if(video(0x887572d5,0,0,128) || cpu.load(136)!=0x02010002 ||
       video(0xe558748d,2,160,0) || cpu.load(160)!=((1280u<<16)|720u)) return 9;
    cpu.store(192,0x01000200);cpu.store(204,1280*4);
    if(!video(0x0bae8772,0,192,0) || video(0xa322db75,0,1,2)!=1) return 10;
    cpu.store(204,1920*4);
    if(video(0x0bae8772,0,192,0) || video(0x887572d5,0,0,128) ||
       cpu.load(136)!=0x01010002 || video(0x40e895d3,0x141,192,0) || cpu.load(192)) return 11;
    cpu.pages.clear();
    cpu.pages.map(0,65536,6);
    cpu.pages.map(page,page*4,6);
    cpu.sysutil.gcm.regions.clear();
    constexpr auto ea=0x30000000u;
    cpu.vm.objects.emplace(1,nova::VirtualAddressSpace::Object{page,page,page,ea});
    cpu.vm.mappings[ea]=1;
    r[6]=ea;
    if(!call(0x15bae46b,64,65536,page*2) || cpu.sysutil.gcm.context) return 12;
    cpu.vm.objects.emplace(2,nova::VirtualAddressSpace::Object{3*page,page,page,ea+page});
    cpu.vm.mappings[ea+page]=2;
    if(call(0x15bae46b,64,65536,2*page) || !cpu.load(64) || cpu.load(cpu.load(64))!=ea) return 13;
    if(call(0xe315a0b2,256) || cpu.load(260)!=ea || cpu.load(268)!=2*page) return 14;
    auto local=cpu.load(256);
    cpu.store(local+8,123);
    if(cpu.load(local+8)!=123 || call(0x21ac3697,local+8,300) || cpu.load(300)!=8) return 15;
    if(call(0x2922aed0,320) || cpu.load(cpu.load(324))!=0x03000301) return 16;
    if(call(0xa114ec67,2*page,page,340) || cpu.load(cpu.load(324)+4)!=0x0002ffff ||
       call(0xdb23e867,2*page) || cpu.load(cpu.load(324)+4)!=UINT32_MAX) return 17;
    if(cpu.load(call(0xa547adde,0)+8)!=UINT32_MAX ||
       call(0xf80196c1,1)-call(0xf80196c1,0)!=16) return 18;
    r[6]=1280;r[7]=720;
    if(call(0xa53d12ae,0,0,5120) || !call(0xa53d12ae,1,0,4) ||
       cpu.sysutil.gcm.context->buffers[0].height!=720) return 19;
    if(call(0x4ae8d215,2) || !call(0x4ae8d215,4) || !call(0xacee8542,7) ||
       call(0xacee8542,0) || !call(0xacee8542,0)) return 21;
    cpu.pages.map(0,4096,7);
    cpu.store(512,768);cpu.store(516,123);
    if(call(0xa41ef7e8,512)) return 22;
    r[1]=8192;r[2]=42;cpu.pc=144;
    nova::rsx::service_display(cpu,100);
    if(cpu.pc!=144 || cpu.sysutil.gcm.context->front!=UINT32_MAX) return 23;
    nova::rsx::service_display(cpu,16767);
    if(cpu.pc!=768 || r[2]!=123 || cpu.sysutil.gcm.context->front!=0) return 24;
    cpu.pc=cpu.lr;
    nova::rsx::service_display(cpu,17000);
    if(cpu.pc!=144 || r[2]!=42 || r[1]!=8192) return 25;
    if(call(0xdb23e867,0) || cpu.load(cpu.load(324))!=UINT32_MAX) return 26;
    r[6]=2;
    if(call(0x626e8518,ea,0,page) || call(0x626e8518,ea+page,page,page) ||
       cpu.load(cpu.load(324))!=0x03000301) return 27;
    auto& g=*cpu.sysutil.gcm.context;
    if(cpu.load(call(0x0e6b0dae,0)+4)!=5120) return 29;
    r[6]=4*page;r[7]=5120;r[8]=7;r[9]=0;r[10]=0;
    if(call(0xd0b1d189,0,0,0) || !g.tile_at(0,page) || g.tile_at(0,4*page)) return 30;
    if(!call(0xd0b1d189,0,0,1) || !g.tile_at(0,0) ||
       call(0xd9b7653e,0) || g.tile_at(0,0) || call(0x4524cccd,0) || !g.tile_at(0,0) ||
       call(0xbd6d60d9,0) || g.tiles[0]) return 31;
    r[6]=768;r[7]=0;cpu.store(r[1]+140,255);
    if(call(0xd34a420d,0,page,1280) || !g.zcull[0] || g.zcull[0]->stencil_mask!=255 ||
       call(0xa75640e8,0) || g.zcull[0]) return 32;
    if(call(0xa41ef7e8,0) || call(0x4ae8d215,1)) return 33;
    r[6]=2;r[7]=2;
    if(call(0xa53d12ae,1,page,16)) return 34;
    cpu.store(local+page+16,0x12345678);
    cpu.store(640,ea);cpu.store(644,ea+4);cpu.store(648,ea);
    if(!call(0x21397818,640,1) || cpu.load(648)!=ea) return 35;
    cpu.store(644,ea+16);
    if(call(0x21397818,640,1) || cpu.load(648)!=ea+8) return 36;
    nova::rsx::service_display(cpu,18000);
    if(g.front!=0) return 37;
    cpu.store(g.control(),8);
    nova::rsx::service_display(cpu,19000);
    if(g.front!=1 || cpu.load(g.control()+4)!=8 || g.scanout.size()!=16 ||
       g.scanout[8]!=0x12 || g.scanout[11]!=0x78) return 38;
    cpu.store(ea+8,0x00041ffc);cpu.store(ea+12,0);cpu.store(g.control(),16);
    try {nova::rsx::service_display(cpu,20000);return 39;}
    catch(const std::runtime_error&) {if(cpu.load(g.control()+4)!=8) return 40;}
    // One 2x2 linear surface with row padding, then a masked red clear.
    unsigned cursor=8;
    for(unsigned word:{0x00140200u,2u<<16,2u<<16,0x108u,16u,page,
                       0x40220u,1u,0x81d90u,0xffab0000u,16u}) {
        cpu.store(ea+cursor,word);cursor+=4;
    }
    cpu.store(local+page+8,0x11223344);
    cpu.store(g.control(),cursor);
    nova::rsx::service_display(cpu,21000);
    if(cpu.load(local+page+16)!=0x12ab5678 || cpu.load(local+page+8)!=0x11223344 ||
       cpu.load(g.control()+4)!=cursor) return 41;
    if(call(0x06edea9e,512)) return 42;
    cpu.store(ea+cursor,0x4eb00);cpu.store(ea+cursor+4,765);
    cpu.store(g.control(),cursor+8);
    nova::rsx::service_display(cpu,22000);
    if(cpu.pc!=768 || r[3]!=765) return 43;
    cpu.pc=cpu.lr;
    nova::rsx::service_display(cpu,23000);
    cursor+=8;
    auto start=cursor;
    for(unsigned w:{0x40064u,48u,0x40068u,42u,0x4006cu,100u}) {
        cpu.store(ea+cursor,w);cursor+=4;
    }
    cpu.store(g.control(),cursor);
    nova::rsx::service_display(cpu,24000);
    if(cpu.load(g.control()+4)!=start+8 || cpu.load(g.labels()+48)) return 44;
    cpu.store(g.labels()+48,42);
    nova::rsx::service_display(cpu,25000);
    if(cpu.load(g.control()+4)!=cursor || cpu.load(g.labels()+48)!=100) return 45;
    // The full-row fast path must obey scissor bounds, guest byte order
    // and the same reservation invalidation rules as ordinary stores.
    auto physical=cpu.translate(local+page,4,nova::MemoryManager::Read);
    auto ticket=cpu.reservations.reserve(physical,cpu.memory);
    nova::rsx::surface_method(cpu,g,0x8c0,0x10001);
    nova::rsx::surface_method(cpu,g,0x1d90,0x55443322);
    nova::rsx::surface_method(cpu,g,0x1d94,0xf0);
    if(ticket->valid || cpu.load(local+page+20)!=0x55443322 ||
       cpu.load(local+page+16)!=0x12ab5678 || cpu.load(local+page+8)!=0x11223344) return 46;
    // Split one instruction across submissions, then load a second
    // instruction and two vectors of constants using incrementing ports.
    auto submit=[&](std::initializer_list<unsigned> packet) {
        for(auto value:packet) { cpu.store(ea+cursor,value);cursor+=4; }
        cpu.store(g.control(),cursor);
        nova::rsx::service_display(cpu,26000);
    };
    auto& v=g.vertex;
    submit({0x81e9c,7,7,0x80b80,10,11});
    if(v.valid.any() || v.load!=7 || v.start!=7 || v.lanes!=2) return 47;
    submit({0x180b88,12,13,14,15,16,17,0x241efc,4,1,2,3,4,5,6,7,8});
    if(v.valid.count()!=2 || !v.valid[7] || !v.valid[8] || v.load!=9 ||
       v.code[7]!=nova::rsx::VertexProgram::Quad{10,11,12,13} || v.code[8][3]!=17 ||
       v.constant!=6 || v.constants[4][3]!=4 || v.constants[5][0]!=5) return 48;
    submit({0x41e9c,7,0x40b80,99,0x41e9c,511});
    if(v.code[7][0]!=10 || v.lanes) return 49;
    try {v.write(0xb84,11);return 50;} catch(const std::runtime_error&) {}
    submit({0x100b80,1,2,3,4,0x141efc,511,5,6,7,8});
    try {v.write(0xb80,0);return 51;} catch(const std::runtime_error&) {}
    try {v.write(0x1f00,0);return 52;} catch(const std::runtime_error&) {}
    try {v.write(0x1ea0,512);return 53;} catch(const std::runtime_error&) {}
    if(v.code[511][3]!=4 || v.constants[511][3]!=8 || v.start!=7) return 54;
    submit({0x81680,page,0x80008000,0x81740,0x1044,0x822});
    cpu.store(local+page+32,0xff0080ff);
    cpu.store(ea+0x8008,0x3fc00000);
    cpu.store(ea+0x800c,0xc0000000);
    if(nova::rsx::vertex_attribute(cpu,g,0,2)!=std::array<float,4>{1,0,128.f/255,1} ||
       nova::rsx::vertex_attribute(cpu,g,1,1)!=std::array<float,4>{1.5f,-2,0,1}) return 55;
    try {nova::rsx::vertex_attribute(cpu,g,0,UINT32_MAX);return 56;} catch(const std::runtime_error&) {}
    try {nova::rsx::vertex_attribute(cpu,g,16,0);return 57;} catch(const std::runtime_error&) {}
    submit({0x41684,0x8ffffffc});
    try {nova::rsx::vertex_attribute(cpu,g,1,0);return 58;} catch(const std::runtime_error&) {}
    submit({0x40b40,1,0x81a00,0x140,0x12,0x41808,5});
    if(g.registers[0xb40/4]!=1 || g.registers[0x1a04/4]!=0x12 ||
       g.registers[0x1808/4]!=5) return 74;
    auto reject=[&](unsigned method,unsigned value,std::string_view reason) {
        try {nova::rsx::surface_method(cpu,g,method,value);}
        catch(const std::runtime_error& e) {return std::string_view(e.what()).starts_with(reason);}
        return false;
    };
    if(!reject(0x1808,3,"invalid GCM begin") ||
       !reject(0x1814,0,"unsupported GCM method") || g.registers[0x1808/4]!=5) return 75;
    submit({0x41808,0});
    if(!reject(0x1814,0,"invalid GCM draw") || !reject(0x1808,11,"invalid GCM begin") ||
       !reject(0x1808,0,"invalid GCM begin")) return 76;
    // The previously bound arrays supply one U8x4 and one F32x2 per vertex.
    // Split the first vertex across two FIFO packets.
    submit({0x41808,5,0x41818,0xff0080ff});
    submit({0x40141818,0x3f800000,0x40000000,0x00ff00ff,0xc0000000,0});
    if(!reject(0x1808,0,"unsupported GCM shader execution") ||
       g.inline_vertices.size()!=2 ||
       g.inline_vertices[0][0]!=std::array<float,4>{1,0,128.f/255,1} ||
       g.inline_vertices[0][1]!=std::array<float,4>{1,2,0,1} ||
       g.inline_vertices[1][1][0]!=-2) return 77;
    g.inline_words.pop_back();
    if(!reject(0x1808,0,"invalid GCM inline vertex stream")) return 78;
    g.inline_words.clear();
    submit({0x41808,0});
    // Interleave 2D surface setup on channel 3 and an inline upload on
    // channel 5. The fourth input word per row is padding.
    cpu.store(local+page+80,0xcafebabe);
    submit({0x46188,0xfeed0000,0x86300,10,0x00200020,0x4630c,page+64,
            0x10a300,4,1,0x20003,0x20004,0x20a400,11,22,33,44,55,66,77,88});
    if(cpu.load(local+page+68)!=11 || cpu.load(local+page+76)!=33 ||
       cpu.load(local+page+80)!=0xcafebabe || cpu.load(local+page+100)!=55 ||
       cpu.load(local+page+108)!=77) return 68;
    try {nova::rsx::image_transfer(cpu,g,0xa400,9);return 69;} catch(const std::runtime_error&) {}
    submit({0x46188,0xfeed0001,0x4630c,0x9000,0xca304,0,0x10002,0x10002,
            0x4008a400,0xaa,0xbb});
    if(cpu.load(ea+0x9000)!=0xaa || cpu.load(ea+0x9004)!=0xbb) return 70;
    submit({0x4630c,0xfffffffc,0x4a30c,0x10002});
    try {nova::rsx::image_transfer(cpu,g,0xa400,1);return 71;} catch(const std::runtime_error&) {}
    if(g.transfer.cursor || cpu.load(ea+0x9000)!=0xaa) return 72;
    try {submit({0x87ffc,0,0});return 73;} catch(const std::runtime_error&) {}
    cpu.store(g.control()+4,cursor);
    // A subroutine can stall on a label. Preserve its return address
    // across service calls until the semaphore has been acquired.
    unsigned sub=0x4000;
    for(unsigned word:{0x40068u,1234u,0x41d90u,0x01020304u,0x20000u}) {
        cpu.store(ea+sub,word); sub+=4;
    }
    auto ret=cursor+4;
    submit({0x4002,0x40050,9876});
    if(g.fifo_return!=ret || cpu.load(g.control()+4)!=0x4000) return 59;
    cpu.store(g.labels()+48,1234);
    nova::rsx::service_display(cpu,27000);
    if(g.fifo_return || cpu.load(g.control()+4)!=cursor ||
       cpu.load(g.control()+8)!=9876 || g.registers[0x1d90/4]!=0x01020304) return 60;
    try {submit({0x20000});return 61;} catch(const std::runtime_error&) {}
    cpu.store(g.control()+4,cursor);
    try {submit({0x10000002});return 62;} catch(const std::runtime_error&) {}
    if(g.fifo_return) return 63;
    cpu.store(g.control()+4,cursor);
    cpu.store(ea+0x4000,0x5002);
    try {submit({0x4002});return 64;} catch(const std::runtime_error&) {}
    if(g.fifo_return!=cursor || cpu.load(g.control()+4)!=0x4000) return 65;
    // A float spanning an IO mapping boundary must not fall through
    // to the next PPU address when the second IO page is absent.
    auto& regions=cpu.sysutil.gcm.regions;
    regions.clear();
    regions.push_back({ea,0,page});
    g.registers[0x1684/4]=0x80000000u+page-2;
    cpu.store(ea+page-4,0x00003fa0);
    cpu.store(page*2,0);
    cpu.store(page*2+4,0);
    try {nova::rsx::vertex_attribute(cpu,g,1,0);return 66;} catch(const std::runtime_error&) {}
    regions.push_back({page*2,page,page});
    if(nova::rsx::vertex_attribute(cpu,g,1,0)[0]!=1.25f) return 67;
    r[3]=16;
    nova::resolve_hle("cellSysmodule",0x112a5ee9)(cpu);
    if(r[3] || cpu.memory.size()!=5*page || cpu.vm.mappings.contains(local) ||
       cpu.sysutil.gcm.context || cpu.vm.objects.contains(0)) return 20;
}
