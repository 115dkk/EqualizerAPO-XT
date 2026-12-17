#include <cstdlib>
#include <new>

namespace allocation_gate
{
thread_local size_t failSize = 0;
void failNextOfSize(size_t size) noexcept { failSize = size; }
thread_local bool armed = false;
thread_local size_t allocations = 0;
void begin() noexcept { allocations = 0; armed = true; }
size_t end() noexcept { armed = false; return allocations; }
void* allocate(size_t size)
{
	if (armed) ++allocations;
	if (failSize != 0 && failSize == size)
	{
		failSize = 0;
		throw std::bad_alloc();
	}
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
}

void* operator new(size_t size) { return allocation_gate::allocate(size); }
void* operator new[](size_t size) { return allocation_gate::allocate(size); }
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete[](void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, size_t) noexcept { std::free(memory); }
void operator delete[](void* memory, size_t) noexcept { std::free(memory); }
void* operator new(size_t size, std::align_val_t alignment) { return allocation_gate::allocateAligned(size, static_cast<size_t>(alignment)); }
void* operator new[](size_t size, std::align_val_t alignment) { return allocation_gate::allocateAligned(size, static_cast<size_t>(alignment)); }
void operator delete(void* memory, std::align_val_t) noexcept { std::free(memory); }
void operator delete[](void* memory, std::align_val_t) noexcept { std::free(memory); }
void operator delete(void* memory, size_t, std::align_val_t) noexcept { std::free(memory); }
void operator delete[](void* memory, size_t, std::align_val_t) noexcept { std::free(memory); }
