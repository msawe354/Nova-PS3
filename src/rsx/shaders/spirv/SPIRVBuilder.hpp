#pragma once
#include "rsx/shaders/ShaderProgram.hpp"
#include <bit>
#include <map>
#include <stdexcept>

namespace nova::rsx {
using Id=uint32_t;
using Words=std::vector<Id>;
// SPIR-V 1.0 logical addressing, straight-line SSA. Keep the declarations
// ahead of the function regardless of when an input or literal is discovered.
struct Builder {
    Words globals,decorations,body,interfaces;
    std::map<Quad,Id> constants;
    std::map<unsigned,Id> inputs;
    Shader shader;
    Id next=1,ext=next++,void_t=next++,fn=next++,f32=next++,vec=next++,vec2=next++,main=next++;
    Id image_type{},sampled{},sampler{};
    bool fragment;
    static void emit(Words& dst,Id op,const Words& args) {
        dst.push_back((Id(args.size()+1)<<16)|op);
        dst.insert(dst.end(),args.begin(),args.end());
    }
    explicit Builder(bool frag):fragment(frag) {
        emit(globals,19,{void_t});
        emit(globals,33,{fn,void_t});
        emit(globals,22,{f32,32});
        emit(globals,23,{vec,f32,4});
        emit(globals,23,{vec2,f32,2});
        emit(body,54,{void_t,main,0,fn});
        emit(body,248,{next++});
    }
    Id op(Id code,Words args,Id type=0) {
        Id result=next++;
        args.insert(args.begin(),{type?type:vec,result});
        emit(body,code,args);
        return result;
    }
    Id literal(Quad q) {
        if(auto it=constants.find(q);it!=constants.end()) return it->second;
        Id result=next++;
        Words parts{vec,result};
        for(auto w:q) {
            Id c=next++;
            emit(globals,43,{f32,c,w});
            parts.push_back(c);
        }
        emit(globals,44,parts);
        constants.emplace(q,result);
        return result;
    }
    Id value(float x,float y,float z,float w) {
        return literal(std::bit_cast<Quad>(std::array{x,y,z,w}));
    }
    Id splat(float x) {return value(x,x,x,x);}
    Id variable(Id storage,Id type) {
        Id pointer=next++,id=next++;
        emit(globals,32,{pointer,storage,type});
        emit(globals,59,{pointer,id,storage});
        return id;
    }
    Id io(Id storage,unsigned index,bool position=false) {
        Id id=variable(storage,vec);
        interfaces.push_back(id);
        emit(decorations,71,{id,position?11u:30u,position?0u:index});
        return id;
    }
    Id input(unsigned i) {
        if(i>=16) throw std::runtime_error("unsupported GCM shader input");
        if(!inputs.contains(i)) inputs[i]=op(61,{io(1,i)});
        shader.inputs|=1u<<i;
        return inputs.at(i);
    }
    void output(unsigned i,Id data,bool position=false) {
        if(!position) shader.outputs|=1u<<i;
        emit(body,62,{io(3,i,position),data});
    }
    Id texture(unsigned unit,Id uv) {
        if(!fragment || unit!=0) throw std::runtime_error("unsupported GCM texture unit");
        if(!sampler) {
            image_type=next++;sampled=next++;
            emit(globals,25,{image_type,f32,1,0,0,0,1,0});
            emit(globals,27,{sampled,image_type});
            sampler=variable(0,sampled);
            emit(decorations,71,{sampler,34,0});
            emit(decorations,71,{sampler,33,0});
            shader.textures=1;
        }
        Id image=op(61,{sampler},sampled);
        return op(87,{image,op(79,{uv,uv,0,1},vec2)});
    }
    Id merge(Id prior,Id current,unsigned mask) {
        if(mask==15) return current;
        if(!prior) prior=splat(0);
        Words a{prior,current};
        for(unsigned i=0;i<4;i++) a.push_back(i+((mask>>i&1)*4));
        return op(79,a);
    }
    Id source(Id id,unsigned swizzle,bool neg,bool absolute) {
        if(!id) throw std::runtime_error("invalid GCM uninitialized register");
        if(swizzle!=0xe4) id=op(79,{id,id,swizzle&3,(swizzle>>2)&3,(swizzle>>4)&3,(swizzle>>6)&3});
        if(absolute) id=op(12,{ext,4,id});
        return neg?op(127,{id}):id;
    }
    Id arithmetic(unsigned opcode,Id x,Id y,Id z) {
        switch(opcode) {
        case 1:return x;
        case 2:return op(133,{x,y});
        case 3:return op(129,{x,y});
        case 4:return op(129,{op(133,{x,y}),z});
        case 5:case 6: {
            if(opcode==5) x=merge(x,splat(0),8);
            Id dot=op(148,{x,y},f32);
            return op(80,{dot,dot,dot,dot});
        }
        case 8:case 9:return op(12,{ext,opcode==8?37u:40u,x,y});
        case 16:case 17:return op(12,{ext,opcode==16?10u:8u,x});
        default:throw std::runtime_error("unsupported GCM shader operation");
        }
    }
    Id clamp(Id x) {return op(12,{ext,43,x,splat(0),splat(1)});}
    Shader finish() {
        emit(body,253,{});emit(body,56,{});
        auto& dst=shader.words;
        dst={0x07230203,0x10000,0,next,0};
        emit(dst,17,{1});
        emit(dst,11,{ext,0x4c534c47,0x6474732e,0x3035342e,0});
        emit(dst,14,{0,1});
        Words entry{fragment?4u:0u,main,0x6e69616d,0};
        entry.insert(entry.end(),interfaces.begin(),interfaces.end());
        emit(dst,15,entry);
        if(fragment) emit(dst,16,{main,7});
        for(auto s:{&decorations,&globals,&body}) dst.insert(dst.end(),s->begin(),s->end());
        return std::move(shader);
    }
};
}
