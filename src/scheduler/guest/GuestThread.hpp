#pragma once
#include "kernel/synchronization/PrivateSemaphores.hpp"
#include "kernel/synchronization/PrivateMutexes.hpp"
#include <array>
#include <cstdint>
#include <map>
#include <chrono>
namespace nova {
struct Ppu;
inline uint64_t thread_clock() {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}
struct ThreadState {
    using Word = std::uint32_t;
    using Address = std::uint64_t;
    std::array<Address, 32> gpr{};
    std::array<double,32> fpr{};
    std::array<std::array<uint8_t,16>,32> vr{};
    Address pc{}, lr{}, ctr{};
    struct { Address source{},initialized{},size{},thread_pointer{},alignment{1}; } tls;
    Word cr{},fpscr{},vrsave{},vscr{};

    bool summary_overflow{},overflow{},carry{};
    uint8_t xer_count{};
    Word read_xer() const {
        return (Word(summary_overflow)<<31)|(Word(overflow)<<30)|(Word(carry)<<29)|xer_count;
    }
    void write_xer(Address value) {
        summary_overflow=(value>>31)&1; overflow=(value>>30)&1; carry=(value>>29)&1;
        xer_count=value&127;
    }
    Word id=1,priority=1001,stack{},stack_size{};
    Word mutex{},condition{},depth{},joining{},spin_word{};
    Address deadline{},join_result{},queue_until{};
    Word queue_wait{};
    bool joinable{},ended{};
    Address exit_code{};
    static constexpr Address return_pc=0xfffffff8;
};
struct GuestScheduler {
    PrivateSemaphores semaphores;
    PrivateMutexes kernel_mutexes;
    std::map<uint32_t,ThreadState> other;
    uint32_t serial=1,slice{};
    bool reschedule{};
    // True when host blocking or an expired guest timer made device time observable.
    bool schedule(Ppu&,unsigned* budget=nullptr);
    void finish(Ppu&);
    void create(Ppu&);
    void join(Ppu&);
};
}
