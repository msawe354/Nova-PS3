#pragma once
#include <cstdint>
#include <string>
#include <optional>
#include <array>
namespace nova {
struct Ppu;
struct Dialog {
    uint32_t flags{},callback{},data{};
    std::string text;
    std::optional<int> answer;
    std::optional<uint64_t> deadline;
    bool exit_on_close{};
    unsigned bars{};
    std::array<unsigned,2> progress{};
    std::array<std::string,2> labels{};
    void* window{};
    ~Dialog();
    bool choose(int button);
    void present();
    void update();
};
struct DialogReply {uint32_t callback,button,data;};
std::optional<DialogReply> take_dialog_reply(Ppu&);
}
