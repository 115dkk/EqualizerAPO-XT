#pragma once
#include <utility>
#include "Tests/AndroidTestCompat.h"
namespace winutil
{
class UniqueHandle
{
public:
	UniqueHandle() = default;
	explicit UniqueHandle(HANDLE value) : value_(value) {}
	~UniqueHandle() { reset(); }
	UniqueHandle(const UniqueHandle&) = delete;
	UniqueHandle& operator=(const UniqueHandle&) = delete;
	UniqueHandle(UniqueHandle&& other) noexcept : value_(std::exchange(other.value_, nullptr)) {}
	UniqueHandle& operator=(UniqueHandle&& other) noexcept
	{
		if (this != &other) { reset(); value_ = std::exchange(other.value_, nullptr); }
		return *this;
	}
	HANDLE get() const { return value_; }
	explicit operator bool() const { return value_ != nullptr && value_ != INVALID_HANDLE_VALUE; }
	void reset(HANDLE value = nullptr)
	{
		if (*this) CloseHandle(value_);
		value_ = value;
	}
private:
	HANDLE value_ = nullptr;
};
}
