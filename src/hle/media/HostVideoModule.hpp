#pragma once
namespace nova {
// Polymorphic lifetime for an actually loaded host codec provider.
struct HostVideoModule { virtual ~HostVideoModule()=default; virtual bool has_guest_clients() const noexcept {return false;} };
}
