#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
namespace nova {
struct Ppu;
inline constexpr uint32_t save_return_pc=0xfffffff4;
void resume_save(Ppu&);
enum class SaveChoice {Load,Save,Delete};
// A negative index cancels. A delete choice includes explicit confirmation.
using SavePicker=std::function<int(SaveChoice,const std::vector<std::string>&,unsigned)>;
void set_save_picker(Ppu&,SavePicker);
int choose_save(SaveChoice,const std::vector<std::string>&,unsigned);
}
