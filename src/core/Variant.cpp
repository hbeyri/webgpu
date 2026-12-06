// TVariant is a template, so all of its code is in Variant.h. This file only
// holds its unit tests.
#include "Variant.h"

// The app is compiled with DOCTEST_CONFIG_DISABLE and skips everything below
#ifndef DOCTEST_CONFIG_DISABLE

#include <doctest/doctest.h>

#include <concepts>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using HB::TVariant;

namespace HB::Variant::Internals
{
	// Like a C struct from a library such as WebGPU: it has no operator==
	struct NotComparable
	{
		int m_Value;
	};

	// Counts how many of it are alive, to check that TVariant constructs and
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

	// Not trivial to copy or destroy, but usable at compile time, to check
	// the non-trivial paths of TVariant in constexpr code
	struct NonTrivial
	{
		constexpr NonTrivial(int value) : m_Value(value)
		{
		}

		constexpr NonTrivial(NonTrivial const& other) : m_Value(other.m_Value)
		{
		}

		constexpr NonTrivial& operator=(NonTrivial const& other)
		{
			m_Value = other.m_Value;
			return *this;
		}

		constexpr ~NonTrivial()
		{
		}

		int m_Value;
	};

	// Switches the type a TVariant of trivial types holds at compile time
	constexpr double SwitchTypesAtCompileTime()
	{
		TVariant<int, double> variant = 1;
		variant = 2.5;
		double const half = Get<double>(variant);
		variant.Emplace<0>(3);
		TVariant<int, double> copy = variant;
		return Get<int>(copy) + half;
	}

	// Copies, assigns and switches a TVariant of a non-trivial type at
	// compile time
	constexpr int UseNonTrivialAtCompileTime()
	{
		TVariant<NonTrivial, char> variant(std::in_place_index<0>, 1);
		TVariant<NonTrivial, char> copy = variant;
		copy = TVariant<NonTrivial, char>('a');
		copy = variant;
		variant.Emplace<1>('b');
		variant = copy;
		return Get<0>(variant).m_Value + copy.Visit([](auto const& value) {
			if constexpr (std::is_same_v<std::remove_cvref_t<decltype(value)>, NonTrivial>)
			{
				return value.m_Value;
			}
			else
			{
				return int(value);
			}
		});
	}

	// Holds an int, so that a TVariant can be set to a part of the value it holds
	struct Box
	{
		int m_Value;
	};

	// Sets a TVariant to the int inside the Box it holds. Switching to int
	// destroys the Box, so the int has to be read before that: at compile time,
	// reading it afterwards doesn't compile.
	constexpr int AssignPartOfValueAtCompileTime()
	{
		TVariant<int, Box> variant = Box{7};
		variant = Get<1>(variant).m_Value;
		return Get<0>(variant);
	}

	// A tree node: a number, or a list of child nodes. A TVariant can be set
	// to one of its children's.
	struct Node
	{
		TVariant<int, std::vector<Node>> m_Value;
	};

	// Code in a template, where the TVariant's type depends on a template
	// parameter, calls Get without writing `variant.template Get<0>()`
	template <typename VariantType>
	constexpr auto GetFirst(VariantType const& variant)
	{
		return Get<0>(variant);
	}

	// Whether TryGet<0> takes a VariantType: not a temporary one, since the
	// pointer would outlive it
	template <typename VariantType>
	concept CanTryGet = requires(VariantType&& variant) { TryGet<0>(std::forward<VariantType>(variant)); };

	// A visitor that names the type it gets
	struct TypeName
	{
		char const* operator()(int) const
		{
			return "int";
		}

		char const* operator()(std::string const&) const
		{
			return "string";
		}
	};
} // namespace HB::Variant::Internals

using HB::Variant::Internals::AssignPartOfValueAtCompileTime;
using HB::Variant::Internals::CanTryGet;
using HB::Variant::Internals::Counted;
using HB::Variant::Internals::GetFirst;
using HB::Variant::Internals::Node;
using HB::Variant::Internals::NonTrivial;
using HB::Variant::Internals::NotComparable;
using HB::Variant::Internals::SwitchTypesAtCompileTime;
using HB::Variant::Internals::TypeName;
using HB::Variant::Internals::UseNonTrivialAtCompileTime;

// TVariant works at compile time too, so these are checked when the file compiles
static_assert(TVariant<int, char>().GetIndex() == 0);
static_assert(Get<0>(TVariant<int, char>()) == 0);
static_assert(TVariant<int, double>(2.5).GetIndex() == 1);
static_assert(Get<double>(TVariant<int, double>(2.5)) == 2.5);
static_assert(Holds<int>(TVariant<int, double>(2)));
static_assert(Get<1>(TVariant<int, int>(std::in_place_index<1>, 3)) == 3);
static_assert(GetFirst(TVariant<int, char>(4)) == 4);
static_assert(TVariant<int, char>(1) == TVariant<int, char>(1));
static_assert(TVariant<int, char>(1) != TVariant<int, char>(2));
static_assert(TVariant<int, char>(1) != TVariant<int, char>(char(1)));
static_assert(TVariant<int, char>('a').Visit([](auto value) { return int(value); }) == 'a');
static_assert(SwitchTypesAtCompileTime() == 5.5);
static_assert(UseNonTrivialAtCompileTime() == 2);
static_assert(AssignPartOfValueAtCompileTime() == 7);

// A TVariant of trivial types is trivial too
static_assert(std::is_trivially_copyable_v<TVariant<int, float>>);
static_assert(std::is_trivially_destructible_v<TVariant<int, NotComparable>>);
static_assert(!std::is_trivially_destructible_v<TVariant<int, std::string>>);
static_assert(!std::is_trivially_copy_constructible_v<TVariant<int, NonTrivial>>);
static_assert(sizeof(TVariant<char, bool>) == 2);

// It copies and moves only when all its types do
static_assert(std::is_copy_constructible_v<TVariant<int, std::string>>);
static_assert(std::is_copy_assignable_v<TVariant<int, std::string>>);
static_assert(!std::is_copy_constructible_v<TVariant<int, std::unique_ptr<int>>>);
static_assert(std::is_move_constructible_v<TVariant<int, std::unique_ptr<int>>>);
static_assert(std::is_move_assignable_v<TVariant<int, std::unique_ptr<int>>>);
static_assert(std::is_nothrow_move_constructible_v<TVariant<int, std::string>>);

// It compares only when all its types do
static_assert(std::equality_comparable<TVariant<int, std::string>>);
static_assert(!std::equality_comparable<TVariant<int, NotComparable>>);
static_assert(!HB::Variant::Internals::EqualityComparableTo<TVariant<int, std::string>, int>);

// A value converts to the type that fits it best, as with overloaded
// functions, but not by narrowing, and not when two types fit equally well
static_assert(std::is_convertible_v<char const*, TVariant<int, std::string>>);
static_assert(HB::Variant::Internals::TConversionIndex<char const*, int, std::string>::value == 1);
static_assert(TVariant<long, int>(1).GetIndex() == 1);
static_assert(HB::Variant::Internals::TConversionIndex<char const*, std::string, bool>::value == 0);
static_assert(!std::is_constructible_v<TVariant<int, std::string>, double>);
static_assert(!std::is_constructible_v<TVariant<int, int>, int>);
static_assert(!std::is_constructible_v<TVariant<int, std::string>, NotComparable>);

// It isn't default-constructible when its first type isn't
static_assert(std::is_default_constructible_v<TVariant<int, Counted>>);
static_assert(!std::is_default_constructible_v<TVariant<Counted, int>>);

// It value-initializes the first type, which works for a const one too, as
// `int const()` does even though `int const x;` doesn't compile
static_assert(std::is_default_constructible_v<TVariant<int const, char>>);
static_assert(TVariant<int const, char>().GetIndex() == 0);

static_assert(std::is_same_v<TVariant<int, std::string>::TypeAt<1>, std::string>);

// TryGet takes a TVariant, but not a temporary one
static_assert(CanTryGet<TVariant<int, char>&>);
static_assert(CanTryGet<TVariant<int, char> const&>);
static_assert(!CanTryGet<TVariant<int, char>>);
static_assert(!CanTryGet<TVariant<int, char> const>);

TEST_CASE("TVariant holds a value of one of its types")
{
	SUBCASE("made without a value, it holds the first type's default value")
	{
		TVariant<std::string, int> variant;
		CHECK(variant.GetIndex() == 0);
		CHECK(Get<0>(variant).empty());
	}

	SUBCASE("made from a value, it holds the type that value converts to")
	{
		TVariant<int, std::string> number = 3;
		CHECK(number.GetIndex() == 0);
		CHECK(Holds<int>(number));
		CHECK(Get<int>(number) == 3);

		TVariant<int, std::string> text = "text";
		CHECK(text.GetIndex() == 1);
		CHECK(Holds<std::string>(text));
		CHECK(Get<std::string>(text) == "text");
	}

	SUBCASE("made in place, by index or by type")
	{
		TVariant<int, std::string> byIndex(std::in_place_index<1>, 3, 'a');
		CHECK(Get<1>(byIndex) == "aaa");
		TVariant<int, std::string> byType(std::in_place_type<std::string>, 2, 'b');
		CHECK(Get<std::string>(byType) == "bb");
	}

	SUBCASE("the same type twice is reached by index")
	{
		TVariant<int, int> first(std::in_place_index<0>, 1);
		TVariant<int, int> second(std::in_place_index<1>, 1);
		CHECK(first.GetIndex() == 0);
		CHECK(second.GetIndex() == 1);
		CHECK(Get<1>(second) == 1);
		CHECK(TryGet<0>(second) == nullptr);
		CHECK(first != second);
	}
}

TEST_CASE("TVariant::Get and TryGet")
{
	TVariant<int, std::string> variant = "a";

	SUBCASE("Get gives a reference to the value")
	{
		Get<1>(variant) += "b";
		Get<std::string>(variant) += "c";
		CHECK(Get<1>(variant) == "abc");
	}

	SUBCASE("Get on a temporary moves the value out")
	{
		TVariant<int, std::unique_ptr<int>> pointerVariant = std::make_unique<int>(3);
		std::unique_ptr<int> pointer = Get<1>(std::move(pointerVariant));
		REQUIRE(pointer != nullptr);
		CHECK(*pointer == 3);
	}

	SUBCASE("TryGet points to the value of that type, or is null")
	{
		REQUIRE(TryGet<std::string>(variant) != nullptr);
		CHECK(*TryGet<1>(variant) == "a");
		CHECK(TryGet<int>(variant) == nullptr);
		CHECK(TryGet<0>(variant) == nullptr);
	}

	SUBCASE("the pointer can change the value")
	{
		if (auto* text = TryGet<std::string>(variant))
		{
			*text = "changed";
		}
		CHECK(Get<std::string>(variant) == "changed");
	}

	SUBCASE("a const TVariant gives a pointer to const")
	{
		TVariant<int, std::string> const& constVariant = variant;
		static_assert(std::is_same_v<decltype(TryGet<1>(constVariant)), std::string const*>);
		static_assert(std::is_same_v<decltype(Get<std::string>(constVariant)), std::string const&>);
		CHECK(*TryGet<1>(constVariant) == "a");
	}
}

TEST_CASE("TVariant changes its value")
{
	SUBCASE("assigning a value of the same type assigns it")
	{
		TVariant<int, std::string> variant = "a";
		std::string const* before = TryGet<std::string>(variant);
		variant = "b";
		CHECK(Get<std::string>(variant) == "b");
		CHECK(TryGet<std::string>(variant) == before);
	}

	SUBCASE("assigning a value of another type switches to it")
	{
		TVariant<int, std::string> variant = "a";
		variant = 3;
		CHECK(Holds<int>(variant));
		CHECK(Get<int>(variant) == 3);
		variant = "b";
		CHECK(Get<std::string>(variant) == "b");
	}

	SUBCASE("it can be set to a part of the value it holds")
	{
		std::string const longText(100, 'x');
		TVariant<std::string, std::vector<std::string>> variant = std::vector<std::string>{longText, "b"};
		variant = Get<1>(variant)[0];
		CHECK(Get<0>(variant) == longText);
	}

	SUBCASE("it can be set to a TVariant inside the value it holds")
	{
		Node copied{std::vector<Node>{Node{1}, Node{2}}};
		copied.m_Value = Get<1>(copied.m_Value)[1].m_Value;
		CHECK(Get<int>(copied.m_Value) == 2);

		Node moved{std::vector<Node>{Node{3}, Node{4}}};
		moved.m_Value = std::move(Get<1>(moved.m_Value)[0].m_Value);
		CHECK(Get<int>(moved.m_Value) == 3);
	}

	SUBCASE("Emplace replaces the value and returns it")
	{
		TVariant<int, std::string> variant = 3;
		std::string& text = variant.Emplace<1>(2, 'x');
		CHECK(text == "xx");
		CHECK(&text == TryGet<1>(variant));
		int& number = variant.Emplace<int>(4);
		CHECK(number == 4);
		CHECK(variant.GetIndex() == 0);
	}
}

TEST_CASE("TVariant copies and moves its value")
{
	SUBCASE("a copy is independent")
	{
		TVariant<int, std::string> variant = "a";
		TVariant<int, std::string> copy = variant;
		Get<1>(copy) = "changed";
		CHECK(Get<1>(variant) == "a");
	}

	SUBCASE("assigning copies the value and its type")
	{
		TVariant<int, std::string> text = "a";
		TVariant<int, std::string> target = 3;
		target = text;
		CHECK(Get<std::string>(target) == "a");
		target = TVariant<int, std::string>(5);
		CHECK(Get<int>(target) == 5);
	}

	SUBCASE("assigning a TVariant to itself keeps its value")
	{
		TVariant<int, std::string> variant = "a";
		TVariant<int, std::string>& sameVariant = variant;
		variant = sameVariant;
		CHECK(Get<std::string>(variant) == "a");
	}

	SUBCASE("it can hold move-only types")
	{
		TVariant<int, std::unique_ptr<int>> variant = std::make_unique<int>(3);
		TVariant<int, std::unique_ptr<int>> moved = std::move(variant);
		REQUIRE(moved.GetIndex() == 1);
		CHECK(*Get<1>(moved) == 3);

		TVariant<int, std::unique_ptr<int>> target = 1;
		target = std::move(moved);
		CHECK(*Get<1>(target) == 3);
	}
}

TEST_CASE("TVariant constructs and destroys its value once")
{
	int aliveCount = 0;
	{
		TVariant<int, Counted> variant = 0;
		CHECK(aliveCount == 0);

		variant.Emplace<Counted>(&aliveCount);
		CHECK(aliveCount == 1);

		TVariant<int, Counted> copy = variant;
		CHECK(aliveCount == 2);

		copy = variant;
		CHECK(aliveCount == 2);

		variant = 1;
		CHECK(aliveCount == 1);

		copy = variant;
		CHECK(aliveCount == 0);

		variant.Emplace<Counted>(&aliveCount);
		variant.Emplace<Counted>(&aliveCount);
		CHECK(aliveCount == 1);

		copy = variant;
		CHECK(aliveCount == 2);
	}
	CHECK(aliveCount == 0);
}

TEST_CASE("TVariant::Visit calls a function with the value")
{
	TVariant<int, std::string> number = 3;
	TVariant<int, std::string> text = "text";

	SUBCASE("the function gets the value with its type")
	{
		CHECK(std::string(number.Visit(TypeName())) == "int");
		CHECK(std::string(text.Visit(TypeName())) == "string");
	}

	SUBCASE("the function can change the value")
	{
		text.Visit([](auto& value) { value += value; });
		CHECK(Get<std::string>(text) == "texttext");
	}

	SUBCASE("on a temporary, the function can move the value out")
	{
		TVariant<int, std::unique_ptr<int>> variant = std::make_unique<int>(3);
		std::unique_ptr<int> pointer = std::move(variant).Visit([](auto&& value) {
			if constexpr (std::is_same_v<std::remove_cvref_t<decltype(value)>, std::unique_ptr<int>>)
			{
				return std::move(value);
			}
			else
			{
				return std::unique_ptr<int>();
			}
		});
		REQUIRE(pointer != nullptr);
		CHECK(*pointer == 3);
	}
}

TEST_CASE("TVariant compares its type and value")
{
	TVariant<int, std::string> three = 3;
	TVariant<int, std::string> text = "3";

	CHECK(three == TVariant<int, std::string>(3));
	CHECK(three != TVariant<int, std::string>(4));
	CHECK(three != text);
	CHECK(text == TVariant<int, std::string>("3"));
}

#endif // DOCTEST_CONFIG_DISABLE
