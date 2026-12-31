#pragma once
#include "hle/HLEModule.hpp"
#include <map>
#include <string>
#include <iosfwd>
namespace nova {
class HleTiming;
class HybridModuleManager {
    struct Guest { uint32_t entry,toc; };
    using Key=std::pair<std::string,uint32_t>;
    std::map<Key,Guest> exports;
    std::map<uint64_t,Key> imports;
public:
    void read_parameters(const Ppu& cpu,uint32_t param,
                         const std::map<uint32_t,unsigned>& inferred_counts={});
    void add_export(std::string module,uint32_t nid,uint32_t entry,uint32_t toc);
    void bind(uint32_t stub,std::string module,uint32_t nid);
    bool invoke(Ppu& cpu,HleTiming* timing=nullptr) const;
    unsigned instructions_before_import(uint64_t pc,unsigned limit) const;
    // Resolve every static function import without invoking guest or host code.
    bool check_imports(const Ppu& cpu,std::ostream& log) const;
    bool has_host_import(const Ppu&,std::string_view module,uint32_t nid) const;
    bool empty() const { return imports.empty(); }
};
}
