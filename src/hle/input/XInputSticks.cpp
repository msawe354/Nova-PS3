#include "hle/input/PadInput.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <string_view>

namespace nova {
PadDeadzone xinput_deadzone(const char* option) {
    if(!option) return {};
    const std::string_view text(option);
    if(text=="auto") return {7849,8689}; // XINPUT_GAMEPAD_{LEFT,RIGHT}_THUMB_DEADZONE
    unsigned pct=0;
    auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),pct);
    if(error!=std::errc{} || end!=text.data()+text.size() || pct>99) return {};
    unsigned radius=(32767*pct+50)/100;
    return {radius,radius};
}
namespace {
// Apply a circular threshold in raw XInput units before guest byte quantisation.
// Map the surviving radial range continuously to the unit disk; Y is positive up
// on the host and positive down in the guest.
void stick(int16_t x,int16_t y,unsigned radius,uint8_t& out_x,uint8_t& out_y) {
    if(!radius) {out_x=pad_axis(x,false);out_y=pad_axis(y,true);return;}
    const auto length=std::hypot(double(x),double(y));
    constexpr double maximum=32767.0;
    if(length<=radius || radius>=maximum) {out_x=out_y=128;return;}
    const auto scale=(std::min(length,maximum)-radius)/((maximum-radius)*length);
    const auto byte=[](double value) {
        value=std::clamp(value,-1.0,1.0);
        return static_cast<uint8_t>(std::lround(128.0+value*(value<0?128.0:127.0)));
    };
    out_x=byte(x*scale);out_y=byte(-double(y)*scale);
}
}
void xinput_sticks(PadSample& p,int16_t lx,int16_t ly,int16_t rx,int16_t ry,PadDeadzone zones) {
    stick(lx,ly,zones.left,p.lx,p.ly);stick(rx,ry,zones.right,p.rx,p.ry);
}
}
