#pragma once
namespace nova {
// Polymorphic lifetime for an actually loaded host codec provider.
struct HostVideoModule { virtual ~HostVideoModule()=default; };
}
