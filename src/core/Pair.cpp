// TPair is a template, so all of its code is in Pair.h. This file only holds
// its unit tests.
#include "Pair.h"

// The app is compiled with DOCTEST_CONFIG_DISABLE and skips everything below
#ifndef DOCTEST_CONFIG_DISABLE

#include <doctest/doctest.h>

#include <concepts>
#include <cstddef>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

using HB::TPair;

namespace HB::Pair::Internals
{
	// Like a C struct from a library such as WebGPU: it has no operator==
	struct NotComparable
	{
		int m_Value;
	};

	// A function that returns two values, the way TPair is meant to be used
	TPair<int, std::string> MakeIdAndName()
	{
		return {7, "seven"};
	}
} // namespace HB::Pair::Internals

using HB::Pair::Internals::MakeIdAndName;
using HB::Pair::Internals::NotComparable;

// TPair works at compile time too, so these are checked when the file compiles
static_assert(std::is_aggregate_v<TPair<int, int>>);
static_assert(TPair<int, char>{1, 'a'}.m_First == 1);
static_assert(TPair<int, char>{1, 'a'}.m_Second == 'a');
static_assert(TPair<int, int>{} == TPair<int, int>{0, 0});
static_assert(TPair<int, int>{1, 2} < TPair<int, int>{1, 3});
static_assert(sizeof(TPair<int, int>) == 2 * sizeof(int));

// A TPair of types without operator== compiles, but can't be compared
static_assert(std::is_aggregate_v<TPair<NotComparable, int*>>);
static_assert(!std::equality_comparable<TPair<NotComparable, int>>);
static_assert(std::equality_comparable<TPair<int, std::string>>);

// C++20 aggregate deduction decays like std::make_pair
static_assert(std::is_same_v<decltype(TPair{1, 2.5}), TPair<int, double>>);
static_assert(std::is_same_v<decltype(TPair{"text", nullptr}), TPair<char const*, std::nullptr_t>>);

TEST_CASE("TPair holds two values")
{
	SUBCASE("made from two values")
	{
		TPair<int, std::string> pair = {3, "three"};
		CHECK(pair.m_First == 3);
		CHECK(pair.m_Second == "three");
	}

	SUBCASE("made without values, both are value-initialized")
	{
		TPair<int, int*> pair;
		CHECK(pair.m_First == 0);
		CHECK(pair.m_Second == nullptr);

		TPair<NotComparable, std::string> structPair;
		CHECK(structPair.m_First.m_Value == 0);
		CHECK(structPair.m_Second.empty());
	}

	SUBCASE("made from one value, the second is value-initialized")
	{
		TPair<std::string, int> pair = {"one"};
		CHECK(pair.m_First == "one");
		CHECK(pair.m_Second == 0);
	}

	SUBCASE("a function returns `{first, second}`")
	{
		TPair<int, std::string> pair = MakeIdAndName();
		CHECK(pair.m_First == 7);
		CHECK(pair.m_Second == "seven");
	}

	SUBCASE("the values can be changed")
	{
		TPair<int, std::string> pair = {1, "a"};
		pair.m_First = 2;
		pair.m_Second += "b";
		CHECK(pair == TPair<int, std::string>{2, "ab"});
	}
}

TEST_CASE("TPair works with structured bindings")
{
	SUBCASE("by value")
	{
		auto [id, name] = MakeIdAndName();
		CHECK(id == 7);
		CHECK(name == "seven");
	}

	SUBCASE("by reference, changing the pair")
	{
		TPair<int, std::string> pair = {1, "a"};
		auto& [id, name] = pair;
		id = 5;
		name = "e";
		CHECK(pair.m_First == 5);
		CHECK(pair.m_Second == "e");
	}
}

TEST_CASE("TPair compares first, then second")
{
	using IntAndString = TPair<int, std::string>;

	CHECK(IntAndString{1, "a"} == IntAndString{1, "a"});
	CHECK(IntAndString{1, "a"} != IntAndString{1, "b"});
	CHECK(IntAndString{1, "a"} != IntAndString{2, "a"});

	CHECK(IntAndString{1, "z"} < IntAndString{2, "a"});
	CHECK(IntAndString{1, "a"} < IntAndString{1, "b"});
	CHECK(IntAndString{2, "a"} > IntAndString{1, "z"});
	CHECK(IntAndString{1, "a"} <= IntAndString{1, "a"});
}

TEST_CASE("TPair copies and moves its values")
{
	SUBCASE("a copy is independent")
	{
		TPair<std::string, std::string> pair = {"a", "b"};
		TPair<std::string, std::string> copy = pair;
		copy.m_First = "changed";
		CHECK(pair.m_First == "a");
	}

	SUBCASE("it can hold move-only types")
	{
		TPair<std::unique_ptr<int>, int> pair = {std::make_unique<int>(3), 4};
		TPair<std::unique_ptr<int>, int> moved = std::move(pair);
		REQUIRE(moved.m_First != nullptr);
		CHECK(*moved.m_First == 3);
		CHECK(moved.m_Second == 4);
	}
}

#endif // DOCTEST_CONFIG_DISABLE
