// SPDX-License-Identifier: GPL-2.0-or-later
// Executable-only interposition, following android/engine/AndroidAllocationGate.cpp.
#include <cstdlib>
#include <new>

namespace allocation_gate
{
thread_local bool armed = false;
thread_local size_t allocations = 0;
thread_local size_t deallocations = 0;
void begin() noexcept { allocations = deallocations = 0; armed = true; }
size_t end() noexcept { armed = false; return allocations + deallocations; }
void* allocate(size_t size)
{
	if (armed) ++allocations;
	if (void* memory = std::malloc(size == 0 ? 1 : size)) return memory;
	throw std::bad_alloc();
}
void* allocateAligned(size_t size, size_t alignment)
{
	if (armed) ++allocations;
	void* memory = nullptr;
	if (posix_memalign(&memory, alignment, size == 0 ? 1 : size) == 0) return memory;
	throw std::bad_alloc();
}
void release(void* memory) noexcept
{
	if (armed && memory != nullptr) ++deallocations;
	std::free(memory);
}
}
void* operator new(size_t n) { return allocation_gate::allocate(n); }
void* operator new[](size_t n) { return allocation_gate::allocate(n); }
void operator delete(void* p) noexcept { allocation_gate::release(p); }
void operator delete[](void* p) noexcept { allocation_gate::release(p); }
void operator delete(void* p, size_t) noexcept { allocation_gate::release(p); }
void operator delete[](void* p, size_t) noexcept { allocation_gate::release(p); }
void* operator new(size_t n, std::align_val_t a) { return allocation_gate::allocateAligned(n, static_cast<size_t>(a)); }
void* operator new[](size_t n, std::align_val_t a) { return allocation_gate::allocateAligned(n, static_cast<size_t>(a)); }
void operator delete(void* p, std::align_val_t) noexcept { allocation_gate::release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { allocation_gate::release(p); }
void operator delete(void* p, size_t, std::align_val_t) noexcept { allocation_gate::release(p); }
void operator delete[](void* p, size_t, std::align_val_t) noexcept { allocation_gate::release(p); }
