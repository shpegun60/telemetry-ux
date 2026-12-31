// The memory of this program: what is freed is written over where a scenario asks for it. In a file of its own, so that no
// compiler sees through it. MIT.
#include "Checks.hpp"
#ifdef Q_OS_WIN
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <new>

static bool poisons = false;

void* operator new(std::size_t size)
{
	if (void* at = std::malloc(size ? size : 1))
		return at;
	throw std::bad_alloc();
}
void operator delete(void* at) noexcept
{
	if (at && poisons)
		std::memset(at, 0xDD, _msize(at));
	std::free(at);
}
void operator delete(void* at, std::size_t) noexcept
{
	operator delete(at);
}
void files::poison(bool on)
{
	poisons = on;
}
#else
void files::poison(bool) {}
#endif
