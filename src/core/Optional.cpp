// TOptional is a template, so all of its code is in Optional.h. This file only
// holds its unit tests.
#include "Optional.h"

// The app is compiled with DOCTEST_CONFIG_DISABLE and skips everything below
#ifndef DOCTEST_CONFIG_DISABLE

#include <doctest/doctest.h>

#include <concepts>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using HB::TOptional;

namespace HB::Optional::Internals
{
	// A function that may have nothing to return, the way TOptional is meant
	// to be used
	TOptional<int> ParseDigit(char c)
	{
		if (c < '0' || c > '9')
		{
			return {};
		}
		return c - '0';
	}

	// Like a C struct from a library such as WebGPU: it has no operator==
	struct NotComparable
	{
		int m_Value;
	};

	// Counts how many of it are alive, to check that TOptional constructs and
	// destroys its value exactly once
	struct Counted
	{
		explicit Counted(int* aliveCount) : m_AliveCount(aliveCount)
		{
			++*m_AliveCount;
		}

		Counted(Counted const& other) : m_AliveCount(other.m_AliveCount)
		{
			++*m_AliveCount;
		}

		Counted& operator=(Counted const&) = default;

		~Counted()
		{
			--*m_AliveCount;
		}

		int* m_AliveCount;
	};

	// A type without a default constructor
	struct NoDefault
	{
		explicit NoDefault(int value) : m_Value(value)
		{
		}

		int m_Value;
	};

	// An aggregate, to check that braced values work
	struct Point
	{
		int m_X;
		int m_Y;
	};

	// Whether TryGetValue can be called on a T, which may be a temporary
	template <typename T>
	concept CanTryGetValue = requires(T&& optional) { std::forward<T>(optional).TryGetValue(); };

	// Copies an empty TOptional over a full one at compile time
	constexpr bool CopyEmptyOverFullAtCompileTime()
	{
		TOptional<int> full = 3;
		TOptional<int> empty;
		full = empty;
		return !full.HasValue();
	}

	// Adds one at compile time through a TOptional, to check that Emplace and
	// assignment work in constexpr code
	constexpr int AddOneAtCompileTime(int value)
	{
		TOptional<int> optional;
		optional.Emplace(value);
		optional = optional.GetValue() + 1;
		return optional.GetValue();
	}
} // namespace HB::Optional::Internals

using HB::Optional::Internals::AddOneAtCompileTime;
using HB::Optional::Internals::CanTryGetValue;
using HB::Optional::Internals::CopyEmptyOverFullAtCompileTime;
using HB::Optional::Internals::Counted;
using HB::Optional::Internals::NoDefault;
using HB::Optional::Internals::NotComparable;
using HB::Optional::Internals::ParseDigit;
using HB::Optional::Internals::Point;

// TOptional works at compile time too, so these are checked when the file compiles
static_assert(!TOptional<int>().HasValue());
static_assert(TOptional<int>(3).HasValue());
static_assert(TOptional<int>(3).GetValue() == 3);
static_assert(TOptional<int>(3) == 3);
static_assert(TOptional<int>() == TOptional<int>());
static_assert(TOptional<int>() != TOptional<int>(0));
static_assert(TOptional<int>().GetValueOr(5) == 5);
static_assert(AddOneAtCompileTime(1) == 2);
static_assert(CopyEmptyOverFullAtCompileTime());

// TryGetValue can't be called on a temporary, const or not: the pointer would dangle
static_assert(CanTryGetValue<TOptional<int>&>);
static_assert(CanTryGetValue<TOptional<int> const&>);
static_assert(!CanTryGetValue<TOptional<int>>);
static_assert(!CanTryGetValue<TOptional<int> const>);

// A TOptional of a trivial type is trivial too
static_assert(std::is_trivially_copyable_v<TOptional<int>>);
static_assert(std::is_trivially_destructible_v<TOptional<NotComparable>>);
static_assert(!std::is_trivially_destructible_v<TOptional<std::string>>);

// It copies and moves only when its value does
static_assert(std::is_copy_constructible_v<TOptional<std::string>>);
static_assert(!std::is_copy_constructible_v<TOptional<std::unique_ptr<int>>>);
static_assert(std::is_move_constructible_v<TOptional<std::unique_ptr<int>>>);
static_assert(std::is_nothrow_move_constructible_v<TOptional<std::string>>);

// It compares only when its value does
static_assert(std::equality_comparable<TOptional<std::string>>);
static_assert(!std::equality_comparable<TOptional<NotComparable>>);

// It converts implicitly only when the value does
static_assert(std::is_convertible_v<char const*, TOptional<std::string>>);
static_assert(!std::is_convertible_v<int, TOptional<NoDefault>>);
static_assert(std::is_constructible_v<TOptional<NoDefault>, int>);

static_assert(std::is_same_v<decltype(TOptional(1)), TOptional<int>>);

TEST_CASE("TOptional holds a value or nothing")
{
	SUBCASE("made without a value, it is empty")
	{
		TOptional<std::string> optional;
		CHECK_FALSE(optional.HasValue());
		CHECK(optional.TryGetValue() == nullptr);
	}

	SUBCASE("made from a value, it holds it")
	{
		TOptional<std::string> optional = "text";
		CHECK(optional.HasValue());
		CHECK(optional.GetValue() == "text");
		CHECK(optional == "text");
	}

	SUBCASE("made in place from arguments")
	{
		TOptional<std::string> optional(std::in_place, 3, 'a');
		CHECK(optional == "aaa");
	}

	SUBCASE("a type without a default constructor")
	{
		TOptional<NoDefault> empty;
		CHECK_FALSE(empty.HasValue());
		TOptional<NoDefault> full(4);
		CHECK(full.GetValue().m_Value == 4);
	}

	SUBCASE("a function returns a value or `{}`")
	{
		CHECK(ParseDigit('7') == 7);
		CHECK_FALSE(ParseDigit('x').HasValue());
	}

	SUBCASE("made from a braced value")
	{
		TOptional<std::vector<int>> numbers({1, 2, 3});
		REQUIRE(numbers.HasValue());
		CHECK(numbers.GetValue().size() == 3);
	}
}

TEST_CASE("TOptional::GetValue, TryGetValue and GetValueOr")
{
	SUBCASE("GetValue gives a reference to the value")
	{
		TOptional<std::string> optional = "a";
		optional.GetValue() += "b";
		CHECK(optional == "ab");
	}

	SUBCASE("GetValue on a temporary moves the value out")
	{
		TOptional<std::unique_ptr<int>> optional = std::make_unique<int>(3);
		std::unique_ptr<int> pointer = std::move(optional).GetValue();
		REQUIRE(pointer != nullptr);
		CHECK(*pointer == 3);
	}

	SUBCASE("TryGetValue points to the value, and can change it")
	{
		TOptional<int> optional = 3;
		if (auto* value = optional.TryGetValue())
		{
			*value = 5;
		}
		CHECK(optional == 5);
	}

	SUBCASE("a const TOptional gives a pointer to const")
	{
		TOptional<int> const optional = 3;
		static_assert(std::is_same_v<decltype(optional.TryGetValue()), int const*>);
		CHECK(*optional.TryGetValue() == 3);
	}

	SUBCASE("GetValueOr gives the value, or the fallback when empty")
	{
		TOptional<std::string> full = "value";
		TOptional<std::string> empty;
		CHECK(full.GetValueOr("fallback") == "value");
		CHECK(empty.GetValueOr("fallback") == "fallback");
	}

	SUBCASE("GetValueOr takes a braced fallback")
	{
		TOptional<std::string> empty;
		CHECK(empty.GetValueOr({}).empty());
		CHECK(std::move(empty).GetValueOr({}).empty());
	}
}

TEST_CASE("TOptional changes its value")
{
	SUBCASE("assigning a value sets it")
	{
		TOptional<std::string> optional;
		optional = "a";
		CHECK(optional == "a");
		optional = "b";
		CHECK(optional == "b");
	}

	SUBCASE("Reset and `= {}` remove the value")
	{
		TOptional<std::string> optional = "a";
		optional.Reset();
		CHECK_FALSE(optional.HasValue());
		optional = "b";
		optional = {};
		CHECK_FALSE(optional.HasValue());
	}

	SUBCASE("`= {}` removes the value of a scalar too, rather than setting it to 0")
	{
		TOptional<int> number = 5;
		number = {};
		CHECK_FALSE(number.HasValue());

		int value = 1;
		TOptional<int*> pointer = &value;
		pointer = {};
		CHECK_FALSE(pointer.HasValue());
	}

	SUBCASE("assigning a scalar value still sets it")
	{
		TOptional<int> number;
		number = 5;
		CHECK(number == 5);
	}

	SUBCASE("assigning a braced value sets it")
	{
		TOptional<Point> point;
		point = {1, 2};
		REQUIRE(point.HasValue());
		CHECK(point.GetValue().m_X == 1);
		CHECK(point.GetValue().m_Y == 2);
	}

	SUBCASE("Emplace replaces the value and returns it")
	{
		TOptional<std::string> optional = "old";
		std::string& value = optional.Emplace(2, 'x');
		CHECK(value == "xx");
		CHECK(&value == optional.TryGetValue());
	}
}

TEST_CASE("TOptional copies and moves its value")
{
	SUBCASE("a copy is independent")
	{
		TOptional<std::string> optional = "a";
		TOptional<std::string> copy = optional;
		copy.GetValue() = "changed";
		CHECK(optional == "a");
	}

	SUBCASE("a copy of an empty TOptional is empty")
	{
		TOptional<std::string> empty;
		TOptional<std::string> copy = empty;
		CHECK_FALSE(copy.HasValue());
	}

	SUBCASE("assigning copies the value, or empties it")
	{
		TOptional<std::string> full = "a";
		TOptional<std::string> target;
		target = full;
		CHECK(target == "a");
		target = TOptional<std::string>();
		CHECK_FALSE(target.HasValue());
	}

	SUBCASE("move-assigning an empty TOptional empties it")
	{
		TOptional<std::string> target = "a";
		TOptional<std::string> empty;
		target = std::move(empty);
		CHECK_FALSE(target.HasValue());
	}

	SUBCASE("it can hold move-only types")
	{
		TOptional<std::unique_ptr<int>> optional = std::make_unique<int>(3);
		TOptional<std::unique_ptr<int>> moved = std::move(optional);
		REQUIRE(moved.HasValue());
		CHECK(*moved.GetValue() == 3);

		TOptional<std::unique_ptr<int>> target;
		target = std::move(moved);
		CHECK(*target.GetValue() == 3);
	}
}

TEST_CASE("TOptional constructs and destroys its value once")
{
	int aliveCount = 0;
	{
		TOptional<Counted> optional;
		CHECK(aliveCount == 0);

		optional.Emplace(&aliveCount);
		CHECK(aliveCount == 1);

		TOptional<Counted> copy = optional;
		CHECK(aliveCount == 2);

		copy = optional;
		CHECK(aliveCount == 2);

		optional.Reset();
		CHECK(aliveCount == 1);

		copy = optional;
		CHECK(aliveCount == 0);

		optional.Emplace(&aliveCount);
		optional.Emplace(&aliveCount);
		CHECK(aliveCount == 1);
	}
	CHECK(aliveCount == 0);
}

TEST_CASE("TOptional compares with other TOptionals and values")
{
	TOptional<int> three = 3;
	TOptional<int> empty;

	CHECK(three == TOptional<int>(3));
	CHECK(three != TOptional<int>(4));
	CHECK(three != empty);
	CHECK(empty == TOptional<int>());

	CHECK(three == 3);
	CHECK(3 == three);
	CHECK(three != 4);
	CHECK(empty != 0);
}

#endif // DOCTEST_CONFIG_DISABLE
