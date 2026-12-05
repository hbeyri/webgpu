#pragma once

#include <compare>

// Two values of any types, like std::pair: for a function that returns two
// things.
//
//     HB::TPair<int, HB::CString> FindUser();
//
//     auto [id, name] = FindUser();   // structured bindings
//     HB::TPair<int, int> size = {640, 480};
//     HB::TPair point = {1, 2.5};     // deduced as TPair<int, double>
//
// It's an aggregate, so `return {first, second};` works and both members,
// m_First and m_Second, are public. A TPair made without values holds two
// value-initialized ones (0 for numbers, nullptr for pointers, {} for C
// structs).
//
// Being an aggregate is also what lets `HB::TPair point = {a, b};` deduce its
// types (C++20 aggregate deduction), decayed as if passed by value: a string
// literal becomes char const*. A user-declared constructor, a private or
// protected member, or a virtual, private or protected base class would make
// it stop being an aggregate.
namespace HB
{

template <typename FirstType, typename SecondType>
struct TPair
{
	FirstType m_First{};
	SecondType m_Second{};

	// Compares m_First, then m_Second. Only usable when both types can be
	// compared; a TPair of types that can't still compiles.
	friend bool operator==(TPair const&, TPair const&) = default;
	friend auto operator<=>(TPair const&, TPair const&) = default;
};

} // namespace HB
