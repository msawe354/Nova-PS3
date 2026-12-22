#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace nova {
// Per execute() invocation, for synchronous host dispatch on the calling thread.
// A nested handler contributes to its parent's inclusive time, never twice to exclusive time.
class HleTiming {
public:
    using Clock=uint64_t (*)() noexcept;
    struct Totals {
        uint64_t calls{},exceptions{},inclusive_ns{},exclusive_ns{},max_call_ns{},max_depth{};
    };
private:
    struct Frame {Frame* parent; uint64_t children_ns{};};
    static uint64_t now() noexcept {
        using namespace std::chrono;
        return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    }
    Clock clock_;
    Frame* active_{};
    uint64_t depth_{};
    Totals totals_;
public:
    explicit HleTiming(Clock clock=now):clock_(clock) {}
    HleTiming(const HleTiming&)=delete;
    HleTiming& operator=(const HleTiming&)=delete;
    const Totals& totals() const noexcept {return totals_;}
    template<class F> void measure(F&& fn) {
        const auto begin=clock_();
        Frame frame{active_};
        active_=&frame;
        totals_.max_depth=std::max(totals_.max_depth,++depth_);
        auto finish=[&](bool threw) noexcept {
            const auto elapsed=clock_()-begin;
            active_=frame.parent;
            --depth_;
            if(active_) active_->children_ns+=elapsed;
            ++totals_.calls;
            totals_.exceptions+=threw;
            totals_.inclusive_ns+=elapsed;
            totals_.exclusive_ns+=elapsed-frame.children_ns;
            totals_.max_call_ns=std::max(totals_.max_call_ns,elapsed);
        };
        try {std::forward<F>(fn)();}
        catch(...) {finish(true);throw;}
        finish(false);
    }
    void print(FILE* out) const noexcept {
        const auto& t=totals_;
        std::fprintf(out,"NOVA_HLE_TIMING calls=%llu exceptions=%llu inclusive_ns=%llu exclusive_ns=%llu max_call_ns=%llu max_depth=%llu\n",
            static_cast<unsigned long long>(t.calls),static_cast<unsigned long long>(t.exceptions),
            static_cast<unsigned long long>(t.inclusive_ns),static_cast<unsigned long long>(t.exclusive_ns),
            static_cast<unsigned long long>(t.max_call_ns),static_cast<unsigned long long>(t.max_depth));
    }
};
}
