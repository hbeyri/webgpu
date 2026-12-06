#pragma once

#include "Abort.h"

#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

// A value that may be missing, like std::optional: for a function that may
// have nothing to return, or a member that is set later.
//
//     HB::TOptional<int> FindIndex(char c)
//     {
//         if (c < '0' || c > '9')
//         {
//             return {};   // no value
//         }
//         return c - '0';
//     }
//
//     auto index = FindIndex('7');
//     if (auto* value = index.TryGetValue())
//     {
//         Use(*value);
//     }
//
// The value is stored inside the TOptional, so it never allocates. A TOptional
// of a type that can be copied with memcpy (int, pointers, C structs) can be
// copied with memcpy too, and works at compile time.
namespace HB
{

template <typename ValueType>
class TOptional;

namespace Optional::Internals
{
	template <typename T>
	struct TIsOptional : std::false_type
	{
	};

	template <typename T>
	struct TIsOptional<TOptional<T>> : std::true_type
	{
	};

	// When the copy and move assignments of a TOptional<T> can be trivial
	template <typename T>
	concept TriviallyCopyAssignable = std::is_trivially_copy_constructible_v<T> && std::is_trivially_copy_assignable_v<T>
		&& std::is_trivially_destructible_v<T>;

	template <typename T>
	concept TriviallyMoveAssignable = std::is_trivially_move_constructible_v<T> && std::is_trivially_move_assignable_v<T>
		&& std::is_trivially_destructible_v<T>;

	template <typename A, typename B>
	concept EqualityComparableTo = requires(A const& a, B const& b) {
		{ a == b } -> std::convertible_to<bool>;
	};
} // namespace Optional::Internals

template <typename ValueType>
class TOptional
{
	static_assert(std::is_object_v<ValueType> && !std::is_array_v<ValueType>,
		"TOptional can only hold an object: not a reference, an array, a function or void");
	static_assert(!std::is_same_v<std::remove_cv_t<ValueType>, std::in_place_t>, "TOptional cannot hold std::in_place_t");

public:
	// No value
	constexpr TOptional() : m_Empty(), m_HasValue(false)
	{
	}

	// A value converted from value. Not explicit when U converts implicitly,
	// so that `return value;` works in a function that returns a TOptional.
	// U defaults to ValueType so that a braced value works too:
	// `TOptional<TArray<int>> numbers({1, 2, 3});`
	template <typename U = std::remove_cv_t<ValueType>>
		requires std::constructible_from<ValueType, U&&>
			&& (!Optional::Internals::TIsOptional<std::remove_cvref_t<U>>::value)
			&& (!std::is_same_v<std::remove_cvref_t<U>, std::in_place_t>)
	constexpr explicit(!std::is_convertible_v<U&&, ValueType>) TOptional(U&& value)
		: m_Value(std::forward<U>(value)), m_HasValue(true)
	{
	}

	// A value made in place from arguments: `TOptional<CString> name(std::in_place, "text");`
	template <typename... ArgTypes>
		requires std::constructible_from<ValueType, ArgTypes&&...>
	constexpr explicit TOptional(std::in_place_t, ArgTypes&&... args)
		: m_Value(std::forward<ArgTypes>(args)...), m_HasValue(true)
	{
	}

	// Copy and move. Each one is trivial when ValueType's is, so that a
	// TOptional<int> is as cheap to copy as an int and stays usable at
	// compile time. The non-trivial versions exclude the trivial case: if both
	// were usable, the trivial one wouldn't count and TOptional<int> wouldn't
	// be trivially copyable.
	constexpr TOptional(TOptional const&)
		requires std::is_trivially_copy_constructible_v<ValueType>
	= default;

	constexpr TOptional(TOptional const& other)
		requires std::is_copy_constructible_v<ValueType> && (!std::is_trivially_copy_constructible_v<ValueType>)
		: m_Empty(), m_HasValue(false)
	{
		if (other.m_HasValue)
		{
			Construct(other.m_Value);
		}
	}

	constexpr TOptional(TOptional&&)
		requires std::is_trivially_move_constructible_v<ValueType>
	= default;

	// other keeps its value, moved from, like std::optional
	constexpr TOptional(TOptional&& other) noexcept(std::is_nothrow_move_constructible_v<ValueType>)
		requires std::is_move_constructible_v<ValueType> && (!std::is_trivially_move_constructible_v<ValueType>)
		: m_Empty(), m_HasValue(false)
	{
		if (other.m_HasValue)
		{
			Construct(std::move(other.m_Value));
		}
	}

	constexpr TOptional& operator=(TOptional const&)
		requires Optional::Internals::TriviallyCopyAssignable<ValueType>
	= default;

	constexpr TOptional& operator=(TOptional const& other)
		requires std::is_copy_constructible_v<ValueType> && std::is_copy_assignable_v<ValueType>
			&& (!Optional::Internals::TriviallyCopyAssignable<ValueType>)
	{
		if (other.m_HasValue)
		{
			Assign(other.m_Value);
		}
		else
		{
			Reset();
		}
		return *this;
	}

	constexpr TOptional& operator=(TOptional&&)
		requires Optional::Internals::TriviallyMoveAssignable<ValueType>
	= default;

	constexpr TOptional& operator=(TOptional&& other) noexcept(
		std::is_nothrow_move_constructible_v<ValueType> && std::is_nothrow_move_assignable_v<ValueType>)
		requires std::is_move_constructible_v<ValueType> && std::is_move_assignable_v<ValueType>
			&& (!Optional::Internals::TriviallyMoveAssignable<ValueType>)
	{
		if (other.m_HasValue)
		{
			Assign(std::move(other.m_Value));
		}
		else
		{
			Reset();
		}
		return *this;
	}

	// Sets the value: `optional = value;`. To remove it, use Reset() or
	// `optional = {};`. U defaults to ValueType so that a braced value works:
	// `pair = {1, 2};`.
	//
	// For a scalar ValueType, `optional = {}` would convert {} to a ValueType
	// more easily than to a TOptional, so it would assign 0 instead of removing
	// the value. Leaving out the scalar case sends it to the move assignment.
	template <typename U = std::remove_cv_t<ValueType>>
		requires std::constructible_from<ValueType, U&&> && std::assignable_from<ValueType&, U&&>
			&& (!(std::is_scalar_v<ValueType> && std::is_same_v<std::decay_t<U>, ValueType>))
			&& (!Optional::Internals::TIsOptional<std::remove_cvref_t<U>>::value)
	constexpr TOptional& operator=(U&& value)
	{
		Assign(std::forward<U>(value));
		return *this;
	}

	constexpr ~TOptional()
		requires std::is_trivially_destructible_v<ValueType>
	= default;

	constexpr ~TOptional()
	{
		Reset();
	}

	constexpr bool HasValue() const
	{
		return m_HasValue;
	}

	// The value. Stops the program if there is none.
	constexpr ValueType& GetValue() &
	{
		CheckHasValue();
		return m_Value;
	}

	constexpr ValueType const& GetValue() const&
	{
		CheckHasValue();
		return m_Value;
	}

	constexpr ValueType GetValue() &&
	{
		CheckHasValue();
		return std::move(m_Value);
	}

	// A pointer to the value, or nullptr if there is none:
	//
	//     if (auto* value = optional.TryGetValue())
	//     {
	//         Use(*value);
	//     }
	constexpr ValueType* TryGetValue() &
	{
		return m_HasValue ? std::addressof(m_Value) : nullptr;
	}

	constexpr ValueType const* TryGetValue() const&
	{
		return m_HasValue ? std::addressof(m_Value) : nullptr;
	}

	// The pointer would outlive a temporary TOptional, const or not
	ValueType* TryGetValue() && = delete;
	ValueType const* TryGetValue() const&& = delete;

	// The value, or fallback if there is none. The fallback can be braced:
	// `name.GetValueOr({})`.
	template <typename U = std::remove_cv_t<ValueType>>
		requires std::copy_constructible<ValueType> && std::convertible_to<U&&, ValueType>
	constexpr ValueType GetValueOr(U&& fallback) const&
	{
		return m_HasValue ? m_Value : static_cast<ValueType>(std::forward<U>(fallback));
	}

	template <typename U = std::remove_cv_t<ValueType>>
		requires std::move_constructible<ValueType> && std::convertible_to<U&&, ValueType>
	constexpr ValueType GetValueOr(U&& fallback) &&
	{
		return m_HasValue ? std::move(m_Value) : static_cast<ValueType>(std::forward<U>(fallback));
	}

	// Destroys the value it holds, if any, then makes a new one from args.
	// Returns a reference to the new value.
	//
	// args must not refer to the value it holds, or to anything inside it:
	// that is destroyed before the new value is made from args, so
	// `optional.Emplace(optional.GetValue())` reads freed memory.
	template <typename... ArgTypes>
		requires std::constructible_from<ValueType, ArgTypes&&...>
	constexpr ValueType& Emplace(ArgTypes&&... args)
	{
		Reset();
		Construct(std::forward<ArgTypes>(args)...);
		return m_Value;
	}

	// Destroys the value it holds, if any, leaving it empty
	constexpr void Reset()
	{
		if (m_HasValue)
		{
			std::destroy_at(std::addressof(m_Value));
			m_HasValue = false;
		}
	}

private:
	// Only when it holds no value
	template <typename... ArgTypes>
	constexpr void Construct(ArgTypes&&... args)
	{
		std::construct_at(std::addressof(m_Value), std::forward<ArgTypes>(args)...);
		m_HasValue = true;
	}

	template <typename U>
	constexpr void Assign(U&& value)
	{
		if (m_HasValue)
		{
			m_Value = std::forward<U>(value);
		}
		else
		{
			Construct(std::forward<U>(value));
		}
	}

	constexpr void CheckHasValue() const
	{
		if (!m_HasValue)
		{
			Abort();
		}
	}

	// m_Value is constructed in this union only while m_HasValue is true, so
	// an empty TOptional doesn't construct a ValueType
	union
	{
		char m_Empty;
		ValueType m_Value;
	};
	bool m_HasValue;
};

// The comparisons are templates outside the class, rather than friends, so
// that neither side is converted to a TOptional to make them match. A friend
// taking `TOptional const&` would be tried with the value converted to a
// TOptional, which can make the compiler check a constraint that depends on
// itself.

// The comparisons check HasValue rather than comparing TryGetValue's pointer
// with nullptr: GCC doesn't allow comparing the address of a member of the
// union that holds the value with nullptr at compile time.

// Two TOptionals are equal when both are empty, or both hold equal values
template <typename ValueType>
	requires Optional::Internals::EqualityComparableTo<ValueType, ValueType>
constexpr bool operator==(TOptional<ValueType> const& a, TOptional<ValueType> const& b)
{
	if (!a.HasValue() || !b.HasValue())
	{
		return a.HasValue() == b.HasValue();
	}
	return a.GetValue() == b.GetValue();
}

// A TOptional equals a value when it holds a value equal to it
template <typename ValueType, typename U>
	requires(!Optional::Internals::TIsOptional<U>::value) && Optional::Internals::EqualityComparableTo<ValueType, U>
constexpr bool operator==(TOptional<ValueType> const& optional, U const& value)
{
	return optional.HasValue() && optional.GetValue() == value;
}

// `HB::TOptional optional = 3;` is a TOptional<int>
template <typename ValueType>
TOptional(ValueType) -> TOptional<ValueType>;

} // namespace HB
