#include "cpu/ppu/vmx/VMXInterpreter.hpp"
#include <iostream>
using namespace nova::vmx;
int main() {
    Registers r{};
    uint32_t cr=0,status=0;
    auto run=[&](unsigned op){execute(r,(1<<16)|(2<<11)|op,cr,status);};
    struct Row {unsigned op,a,b,result,sat;};
    for(auto row:std::initializer_list<Row>{
        {512,0xff000001,0x01000001,0xff000002,1},{896,0x7fffffff,1,0x7fffffff,1},
        {1664,0,1,0,1},{1920,0x80000000,1,0x80000000,1},
        {1410,0xffffffff,0,0,0},{384,0xffffffff,1,1,0},{1408,1,1,1,0},
        {142,0x10000ff,0,0xffff0000,1},{526,0,0xff800000,0xffffff80,0},
        {520,0xff000000,0xff000000,0xfe010000,0},{1544,0x01020304,1,11,0},
        {522,0,0x40200000,0x40000000,0},{906,0,0xbf800000,0,1}}) {
        status=0;
        put(r[1],0,4,row.a);put(r[2],0,4,row.b);
        run(row.op);
        if(lane(r[0],0,4)!=row.result || status!=row.sat) {std::cerr<<row.op;return 1;}
    }
    for(unsigned op:{14,78,142,206,270,334,398,462,782,526,590,654,718,846,974,
                     8,72,264,328,520,584,776,840,32,33,34,36,37,38,39,40,41,
                     1544,1608,1672,1800,1928,452,708,970,394,458,966,1990,1540,1604})
        run(op);
}
