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
    std::map<unsigned,Id> inputs,uint_constants;
    Shader shader;
    Id next=1,ext=next++,void_t=next++,fn=next++,f32=next++,vec=next++,vec2=next++,vec3=next++,main=next++;
    Id image_type{},sampled{},boolean{},boolvec{},u32{};
    std::array<Id,Context::max_draw_textures> samplers{};
    Id fragcoord{};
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
        emit(globals,23,{vec3,f32,3});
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
    Id fragment_coord() {
        if(!fragcoord) {
            const Id var=variable(1,vec);
            interfaces.push_back(var);
            emit(decorations,71,{var,11,15}); // BuiltIn FragCoord, not a varying location
            fragcoord=op(61,{var});
        }
        return fragcoord;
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
    Id texture(unsigned unit,Id uv,bool projective) {
        if(!fragment || unit>=16) throw std::runtime_error("unsupported GCM texture unit");
        const unsigned n=std::popcount(shader.textures);
        unsigned slot=0;
        while(slot<n && shader.texture_units[slot]!=unit) ++slot;
        if(slot==n) {
            if(slot==samplers.size()) throw std::runtime_error("unsupported GCM simultaneous texture units");
            if(!sampled) {
                image_type=next++;sampled=next++;
                emit(globals,25,{image_type,f32,1,0,0,0,1,0});
                emit(globals,27,{sampled,image_type});
            }
            samplers[slot]=variable(0,sampled);
            emit(decorations,71,{samplers[slot],34,0});
            emit(decorations,71,{samplers[slot],33,slot});
            shader.texture_units[slot]=unit;
            shader.textures|=1u<<unit;
        }
        Id image=op(61,{samplers[slot]},sampled);
        // The supported image type is non-array 2D. For TXP, SPIR-V expects
        // (s,t,q), whereas the guest stores q in W, not in Z.
        if(projective) return op(91,{image,op(79,{uv,uv,0,1,3},vec3)}); // OpImageSampleProjImplicitLod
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
    Id component(Id v,unsigned index) {return op(81,{v,index},f32);}
    Id replicate(Id scalar) {return op(80,{scalar,scalar,scalar,scalar});}
    Id dot3(Id x,Id y) {
        // Do not approximate by multiplying zero by a possibly NaN/Inf W.
        const auto xyz=[&](Id v){return op(79,{v,v,0,1,2},vec3);};
        return op(148,{xyz(x),xyz(y)},f32);
    }
    Id homogeneous_dot(Id x,Id y) {
        return replicate(op(129,{dot3(x,y),component(y,3)},f32));
    }
    Id bool_type() {
        if(!boolean) {boolean=next++;emit(globals,20,{boolean});}
        return boolean;
    }
    Id uint_constant(uint32_t n) {
        if(!u32) {u32=next++;emit(globals,21,{u32,32,0});}
        if(auto it=uint_constants.find(n);it!=uint_constants.end()) return it->second;
        Id c=next++;emit(globals,43,{u32,c,n});uint_constants.emplace(n,c);return c;
    }
    Id reciprocal(Id source,bool clamped) {
        const auto x=component(source,0),one=component(splat(1),0);
        const auto zero=uint_constant(0),inf=uint_constant(0x7f800000),bt=bool_type();
        const auto bits=op(124,{x},u32);
        const auto mag=op(199,{bits,uint_constant(0x7fffffff)},u32);
        const auto sign=op(199,{bits,uint_constant(0x80000000)},u32);
        const auto is_zero=op(170,{mag,zero},bt),nonfinite=op(174,{mag,inf},bt);
        // Handle signed zero and infinity without dividing by zero or relying
        // on the driver's relaxed handling of exceptional float operands.
        const auto special=op(166,{is_zero,nonfinite},bt);
        const auto safe=op(169,{special,one,x},f32);
        const auto quotient=op(136,{one,safe},f32);
        const auto signed_inf=op(124,{op(197,{sign,inf},u32)},f32);
        const auto signed_zero=op(124,{sign},f32);
        const auto is_inf=op(170,{mag,inf},bt);
        const auto large=op(169,{is_inf,signed_zero,x},f32); // Preserve NaN.
        Id result=op(169,{is_zero,signed_inf,op(169,{nonfinite,large,quotient},f32)},f32);
        if(clamped) {
            const auto result_bits=op(124,{result},u32);
            const auto magnitude=op(199,{result_bits,uint_constant(0x7fffffff)},u32);
            // Positive floats are ordered the same as their unsigned bits.
            // Clamp their magnitude to [2^-64,2^64] and restore even -0's sign.
            const auto bounded=op(12,{ext,44,magnitude,uint_constant(0x1f800000),uint_constant(0x5f800000)},u32);
            const auto with_sign=op(124,{op(197,{sign,bounded},u32)},f32);
            result=op(169,{op(172,{mag,inf},bt),x,with_sign},f32);
        }
        return replicate(result);
    }
    enum class ScalarApprox : unsigned { Exp2=29,Log2=30,InverseSqrt=32 }; // GLSL.std.450
    Id scalar_approximation(Id source,ScalarApprox fn) {
        const Id x=component(source,0),one=uint_constant(0x3f800000);
        const Id zero=uint_constant(0),inf=uint_constant(0x7f800000),bt=bool_type();
        const Id bits=op(124,{x},u32),mag=op(199,{bits,uint_constant(0x7fffffff)},u32);
        const Id negative=op(174,{bits,uint_constant(0x80000000)},bt);
        const Id is_zero=op(170,{mag,zero},bt),nonfinite=op(174,{mag,inf},bt);
        const Id special=op(166,{is_zero,nonfinite},bt);
        const Id replace=fn==ScalarApprox::Exp2?special:op(166,{special,negative},bt);
        // Log2 and InverseSqrt are undefined for x <= 0. Keep exceptional
        // inputs out of GLSL operations; classify the original IEEE bits instead.
        const Id safe=op(124,{op(169,{replace,one,bits},u32)},f32);
        const Id approx=op(124,{op(12,{ext,static_cast<unsigned>(fn),safe},f32)},u32);
        const auto select=[&](Id pred,Id yes,Id no){return op(169,{pred,yes,no},u32);};
        Id result;
        if(fn==ScalarApprox::Log2) {
            const Id positive=select(nonfinite,inf,approx);
            result=select(is_zero,uint_constant(0xff800000),
                          select(negative,uint_constant(0x7fc00000),positive));
        } else if(fn==ScalarApprox::InverseSqrt) {
            const Id zero_result=select(negative,uint_constant(0xff800000),inf);
            result=select(is_zero,zero_result,select(negative,uint_constant(0x7fc00000),
                          select(nonfinite,zero,approx)));
        } else {
            result=select(is_zero,one,select(nonfinite,select(negative,zero,inf),approx));
        }
        const Id nan=op(172,{mag,inf},bt);
        return replicate(op(124,{select(nan,bits,result)},f32));
    }
    void alpha_test(Id color,unsigned func) {
        if(func<0x200 || func>0x207) throw std::runtime_error("invalid GCM alpha comparison");
        if(func==0x207) return;
        const Id bt=bool_type();
        Id pass;
        if(func==0x200) {
            pass=next++;emit(globals,42,{bt,pass}); // OpConstantFalse
        } else {
            // One fragment push constant for the mutable 8-bit reference.
            const Id block=next++;
            emit(globals,30,{block,f32});emit(decorations,71,{block,2});
            emit(decorations,72,{block,0,35,0}); // Block member offset 0
            const Id push=variable(9,block); // PushConstant
            const Id ref=op(81,{op(61,{push},block),0},f32);
            shader.uses_alpha_reference=true;
            const Id scaled=op(133,{component(clamp(color),3),component(splat(255),0)},f32);
            const Id alpha=op(12,{ext,2,scaled},f32); // GLSL.std.450 RoundEven
            constexpr unsigned relation[]={184,180,188,186,182,190}; // LESS through GEQUAL
            pass=op(relation[func-0x201],{alpha,ref},bt);
        }
        const Id keep=next++,kill=next++;
        emit(body,247,{keep,0});emit(body,250,{pass,keep,kill}); // SelectionMerge, BranchConditional
        emit(body,248,{kill});emit(body,252,{});emit(body,248,{keep});
    }
    Id comparison(unsigned opcode,Id x,Id y) {
        if(!boolvec) {
            const Id bt=bool_type();
            boolvec=next++;emit(globals,23,{boolvec,bt,4});
        }
        // SLT, SGE, SLE, SGT, SNE, SEQ. Only fragment SNE returns true on NaN.
        constexpr unsigned fp_compare[]={184,190,188,186,183,180};
        const auto pred=op(fp_compare[opcode-10],{x,y},boolvec);
        const auto result=op(169,{pred,splat(1),splat(0)}); // OpSelect
        if(fragment) return result;
        // The NV vertex vector comparison differs from its fragment counterpart:
        // an unordered lane yields a floating NaN instead of a boolean 0 or 1.
        const auto unordered=op(166,{op(156,{x},boolvec),op(156,{y},boolvec)},boolvec);
        constexpr uint32_t qnan=0x7fc00000u;
        return op(169,{unordered,literal({qnan,qnan,qnan,qnan}),result});
    }
    Id arithmetic(unsigned opcode,Id x,Id y,Id z) {
        switch(opcode) {
        case 1:return x;
        case 2:return op(133,{x,y});
        case 3:return op(129,{x,y});
        case 4:return op(129,{op(133,{x,y}),z});
        case 5:return replicate(dot3(x,y));
        case 6:return replicate(op(148,{x,y},f32));
        case 7:return op(80,{component(splat(1),0),
                             op(133,{component(x,1),component(y,1)},f32),
                             component(x,2),component(y,3)});
        case 8:case 9:return op(12,{ext,opcode==8?37u:40u,x,y});
        case 10:case 11:case 12:case 13:case 14:case 15:return comparison(opcode,x,y);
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
