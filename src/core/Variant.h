#pragma once

#include "Abort.h"

#include <concepts>
#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

// A value of one of several types, like std::variant: for something that can
// be one of a few different kinds of thing.
//
//     HB::TVariant<int, HB::CString> setting = 3;
//     setting = "text";   // now holds a CString
//
//     if (auto* text = HB::TryGet<HB::CString>(setting))
//     {
//         Use(*text);
//     }
//
//     setting.Visit([](auto const& value) { Use(value); });
//
// It always holds exactly one value. Each type has an index, its position in
// the list (0 for int and 1 for CString above), and the value can be reached
// by index or by type: HB::Get<1>(setting) or HB::Get<HB::CString>(setting).
// A type can appear more than once, as in TVariant<int, int>; such a type can
// only be reached by index.
//
// Get, TryGet and Holds are functions outside the class, like std::get, so
// that code in a template can call them without writing
// `variant.template Get<1>()`. Code outside namespace HB can usually leave
// out the HB:: too, since C++20 finds them from the argument's type, but not
// inside a class with its own member named Get, TryGet or Holds: that member
// hides them, so write HB::Get there.
//
// The value is stored inside the TVariant, so it never allocates. A TVariant
// of types that can be copied with memcpy can be copied with memcpy too, and
// works at compile time.
namespace HB
{

template <typename... Types>
class TVariant;

namespace Variant::Internals
{
	template <typename T>
	struct TIsVariant : std::false_type
	{
	};

	template <typename... Types>
	struct TIsVariant<TVariant<Types...>> : std::true_type
	{
	};

	template <typename T>
	struct TIsInPlace : std::false_type
	{
	};

	template <typename T>
	struct TIsInPlace<std::in_place_type_t<T>> : std::true_type
	{
	};

	template <std::size_t Index>
	struct TIsInPlace<std::in_place_index_t<Index>> : std::true_type
	{
	};

	// The type at Index in Types
	template <std::size_t Index, typename First, typename... Rest>
	struct TTypeAt
	{
		using Type = typename TTypeAt<Index - 1, Rest...>::Type;
	};

	template <typename First, typename... Rest>
	struct TTypeAt<0, First, Rest...>
	{
		using Type = First;
	};

	// T is in Types exactly once, so it can be used instead of an index
	template <typename T, typename... Types>
	concept OccursOnce = (std::size_t(0) + ... + std::size_t(std::is_same_v<T, Types>)) == 1;

	// The index of the first T in Types
	template <typename T, typename... Types>
	constexpr std::size_t IndexOf()
	{
		constexpr bool isSame[] = {std::is_same_v<T, Types>...};
		for (std::size_t index = 0; index < sizeof...(Types); ++index)
		{
			if (isSame[index])
			{
				return index;
			}
		}
		return sizeof...(Types);
	}

	// Where a TVariant keeps its value: a union of one member per type,
	// nested because a union can't have a member per type of a pack. Only the
	// member for the TVariant's index is constructed.
	template <typename... Types>
	union TVariantStorage;

	template <>
	union TVariantStorage<>
	{
	};

	template <typename First, typename... Rest>
	union TVariantStorage<First, Rest...>
	{
		template <typename... ArgTypes>
		constexpr explicit TVariantStorage(std::in_place_index_t<0>, ArgTypes&&... args)
			: m_Head(std::forward<ArgTypes>(args)...)
		{
		}

		template <std::size_t Index, typename... ArgTypes>
			requires(Index > 0)
		constexpr explicit TVariantStorage(std::in_place_index_t<Index>, ArgTypes&&... args)
			: m_Tail(std::in_place_index<Index - 1>, std::forward<ArgTypes>(args)...)
		{
		}

		// Trivial when every member's is, and deleted otherwise: TVariant
		// only uses them when they are trivial. Declared here because the
		// destructors below would stop the moves from being declared.
		TVariantStorage(TVariantStorage const&) = default;
		TVariantStorage(TVariantStorage&&) = default;
		TVariantStorage& operator=(TVariantStorage const&) = default;
		TVariantStorage& operator=(TVariantStorage&&) = default;

		// The TVariant destroys the member it constructed
		constexpr ~TVariantStorage()
			requires std::is_trivially_destructible_v<First> && std::is_trivially_destructible_v<TVariantStorage<Rest...>>
		= default;

		constexpr ~TVariantStorage()
		{
		}

		First m_Head;
		TVariantStorage<Rest...> m_Tail;
	};

	// The member of storage for the type at Index, const if storage is
	template <std::size_t Index, typename StorageType>
	constexpr auto& GetMember(StorageType& storage)
	{
		if constexpr (Index == 0)
		{
			return storage.m_Head;
		}
		else
		{
			return GetMember<Index - 1>(storage.m_Tail);
		}
	}

	// Calls function with std::integral_constant<std::size_t, index>, turning
	// an index known only at run time into one known at compile time. index
	// must be below Count. Returns what function returns, which must be the
	// same type for every index.
	template <std::size_t Count, std::size_t Index = 0, typename FunctionType>
	constexpr decltype(auto) DispatchIndex(std::size_t index, FunctionType&& function)
	{
		if constexpr (Index + 1 < Count)
		{
			if (index != Index)
			{
				return DispatchIndex<Count, Index + 1>(index, std::forward<FunctionType>(function));
			}
		}
		return std::forward<FunctionType>(function)(std::integral_constant<std::size_t, Index>());
	}

	template <typename T>
	struct TArrayOfOne
	{
		T m_Elements[1];
	};

	// One overload per type, so that the converting constructor picks the
	// type a value converts to best, the way overload resolution picks a
	// function, like std::variant does. A type the value would be narrowed
	// to (double to int, a pointer to bool) is left out: `T x[] = {value};`
	// doesn't compile for it.
	template <std::size_t Index, typename T>
	struct TConversionCandidate
	{
		template <typename U>
			requires requires(U&& value) { TArrayOfOne<T>{{std::forward<U>(value)}}; }
		static std::integral_constant<std::size_t, Index> Select(T, U&&);
	};

	template <typename IndexSequence, typename... Types>
	struct TConversionCandidates;

	template <std::size_t... Indices, typename... Types>
	struct TConversionCandidates<std::index_sequence<Indices...>, Types...> : TConversionCandidate<Indices, Types>...
	{
		using TConversionCandidate<Indices, Types>::Select...;
	};

	// std::integral_constant of the index of the type a U converts to for
	// TVariant<Types...>. Not a type when it converts to none of them, or to
	// several equally well, as an int does for TVariant<int, int>.
	template <typename U, typename... Types>
	using TConversionIndex = decltype(TConversionCandidates<std::index_sequence_for<Types...>, Types...>::Select(
		std::declval<U>(), std::declval<U>()));

	// The converting constructor and assignment take a U
	template <typename U, typename... Types>
	concept ConvertsToOne = (!TIsVariant<std::remove_cvref_t<U>>::value) && (!TIsInPlace<std::remove_cvref_t<U>>::value)
		&& requires { typename TConversionIndex<U, Types...>; };

	// When the copy and move assignments of a TVariant<Types...> can be trivial
	template <typename... Types>
	concept TriviallyCopyAssignable = ((std::is_trivially_copy_constructible_v<Types>
		&& std::is_trivially_copy_assignable_v<Types> && std::is_trivially_destructible_v<Types>) && ...);

	template <typename... Types>
	concept TriviallyMoveAssignable = ((std::is_trivially_move_constructible_v<Types>
		&& std::is_trivially_move_assignable_v<Types> && std::is_trivially_destructible_v<Types>) && ...);

	template <typename A, typename B>
	concept EqualityComparableTo = requires(A const& a, B const& b) {
		{ a == b } -> std::convertible_to<bool>;
	};

	// Lets the functions outside TVariant (Get, TryGet) reach its storage
	struct TAccess
	{
		// The storage of variant, const if variant is
		template <typename VariantType>
		static constexpr auto& GetStorage(VariantType& variant)
		{
			return variant.m_Storage;
		}
	};

	template <std::size_t Index, typename... Types>
	using TypeAt = typename TTypeAt<Index, Types...>::Type;
} // namespace Variant::Internals

template <typename... Types>
class TVariant
{
	static_assert(sizeof...(Types) > 0, "A TVariant needs at least one type");
	static_assert(sizeof...(Types) < 256, "A TVariant stores its index in an unsigned char");
	static_assert((... && (std::is_object_v<Types> && !std::is_array_v<Types>)),
		"TVariant can only hold objects: not references, arrays, functions or void");

	using StorageType = Variant::Internals::TVariantStorage<Types...>;

public:
	// The type at Index: TVariant<int, CString>::TypeAt<1> is CString
	template <std::size_t Index>
	using TypeAt = typename Variant::Internals::TTypeAt<Index, Types...>::Type;

	// A value-initialized value of the first type (0 for numbers), like
	// std::variant
	constexpr TVariant()
		requires std::constructible_from<TypeAt<0>>
		: m_Storage(std::in_place_index<0>), m_Index(0)
	{
	}

	// A value of the type that value converts to best, picked the way
	// overload resolution would. Not explicit, so that `variant = value;` and
	// `return value;` work. Doesn't compile when value converts to no type,
	// to several equally well, or only by narrowing (double to int).
	template <typename U>
		requires Variant::Internals::ConvertsToOne<U, Types...>
			&& std::constructible_from<TypeAt<Variant::Internals::TConversionIndex<U, Types...>::value>, U&&>
	constexpr TVariant(U&& value)
		: TVariant(std::in_place_index<Variant::Internals::TConversionIndex<U, Types...>::value>, std::forward<U>(value))
	{
	}

	// A value of the type at Index made in place from arguments:
	// `TVariant<int, CString> name(std::in_place_index<1>, "text");`
	template <std::size_t Index, typename... ArgTypes>
		requires(Index < sizeof...(Types)) && std::constructible_from<TypeAt<Index>, ArgTypes&&...>
	constexpr explicit TVariant(std::in_place_index_t<Index>, ArgTypes&&... args)
		: m_Storage(std::in_place_index<Index>, std::forward<ArgTypes>(args)...), m_Index(static_cast<unsigned char>(Index))
	{
	}

	// A value of type T made in place from arguments:
	// `TVariant<int, CString> name(std::in_place_type<CString>, "text");`
	template <typename T, typename... ArgTypes>
		requires Variant::Internals::OccursOnce<T, Types...> && std::constructible_from<T, ArgTypes&&...>
	constexpr explicit TVariant(std::in_place_type_t<T>, ArgTypes&&... args)
		: TVariant(std::in_place_index<Variant::Internals::IndexOf<T, Types...>()>, std::forward<ArgTypes>(args)...)
	{
	}

	// Copy and move. Each one is trivial when it is for every type, so that
	// a TVariant<int, float> is as cheap to copy as its bytes and stays
	// usable at compile time. The non-trivial versions exclude the trivial
	// case, as in TOptional.
	constexpr TVariant(TVariant const&)
		requires(std::is_trivially_copy_constructible_v<Types> && ...)
	= default;

	constexpr TVariant(TVariant const& other)
		requires(std::is_copy_constructible_v<Types> && ...) && (!(std::is_trivially_copy_constructible_v<Types> && ...))
		: m_Storage(MakeStorageFrom(other)), m_Index(other.m_Index)
	{
	}

	constexpr TVariant(TVariant&&)
		requires(std::is_trivially_move_constructible_v<Types> && ...)
	= default;

	// other keeps its value, moved from, like std::variant
	constexpr TVariant(TVariant&& other) noexcept((std::is_nothrow_move_constructible_v<Types> && ...))
		requires(std::is_move_constructible_v<Types> && ...) && (!(std::is_trivially_move_constructible_v<Types> && ...))
		: m_Storage(MakeStorageFrom(std::move(other))), m_Index(other.m_Index)
	{
	}

	constexpr TVariant& operator=(TVariant const&)
		requires Variant::Internals::TriviallyCopyAssignable<Types...>
	= default;

	// Assigns other's value when both hold the same type. Otherwise destroys
	// the value and copies other's.
	constexpr TVariant& operator=(TVariant const& other)
		requires((std::is_copy_constructible_v<Types> && std::is_copy_assignable_v<Types>) && ...)
			&& (!Variant::Internals::TriviallyCopyAssignable<Types...>)
	{
		AssignFrom(other);
		return *this;
	}

	constexpr TVariant& operator=(TVariant&&)
		requires Variant::Internals::TriviallyMoveAssignable<Types...>
	= default;

	constexpr TVariant& operator=(TVariant&& other) noexcept(
		((std::is_nothrow_move_constructible_v<Types> && std::is_nothrow_move_assignable_v<Types>) && ...))
		requires((std::is_move_constructible_v<Types> && std::is_move_assignable_v<Types>) && ...)
			&& (!Variant::Internals::TriviallyMoveAssignable<Types...>)
	{
		AssignFrom(std::move(other));
		return *this;
	}

	// Sets the value to one of the type value converts to best, picked as in
	// the converting constructor. Assigns it if the TVariant already holds
	// that type; otherwise destroys the value and makes a new one.
	template <typename U>
		requires Variant::Internals::ConvertsToOne<U, Types...>
			&& std::constructible_from<TypeAt<Variant::Internals::TConversionIndex<U, Types...>::value>, U&&>
			&& std::assignable_from<TypeAt<Variant::Internals::TConversionIndex<U, Types...>::value>&, U&&>
	constexpr TVariant& operator=(U&& value)
	{
		constexpr std::size_t index = Variant::Internals::TConversionIndex<U, Types...>::value;
		if (m_Index == index)
		{
			Variant::Internals::GetMember<index>(m_Storage) = std::forward<U>(value);
		}
		else
		{
			ReplaceWithValue<index>(std::forward<U>(value));
		}
		return *this;
	}

	constexpr ~TVariant()
		requires(std::is_trivially_destructible_v<Types> && ...)
	= default;

	constexpr ~TVariant()
	{
		DestroyValue();
	}

	// The index of the type of the value it holds
	constexpr std::size_t GetIndex() const
	{
		return m_Index;
	}

	// Destroys the value, then makes a new one of the type at Index from
	// args. Returns a reference to the new value. As with std::variant, args
	// must not refer to the value or a part of it, which is destroyed before
	// they are used: assign instead, as in `variant = Get<1>(variant)[0];`.
	template <std::size_t Index, typename... ArgTypes>
		requires(Index < sizeof...(Types)) && std::constructible_from<TypeAt<Index>, ArgTypes&&...>
	constexpr TypeAt<Index>& Emplace(ArgTypes&&... args)
	{
		Replace<Index>(std::forward<ArgTypes>(args)...);
		return Variant::Internals::GetMember<Index>(m_Storage);
	}

	// Destroys the value, then makes a new one of type T from args
	template <typename T, typename... ArgTypes>
		requires Variant::Internals::OccursOnce<T, Types...> && std::constructible_from<T, ArgTypes&&...>
	constexpr T& Emplace(ArgTypes&&... args)
	{
		return Emplace<Variant::Internals::IndexOf<T, Types...>()>(std::forward<ArgTypes>(args)...);
	}

	// Calls visitor with the value, whatever its type, and returns what it
	// returns. visitor must take every type and return the same type for
	// each, as a generic lambda usually does:
	//
	//     variant.Visit([](auto const& value) { Use(value); });
	//
	// visitor gets a reference to the value, so it can change it. On a
	// temporary TVariant it gets an rvalue reference, so it can move it out.
	template <typename VisitorType>
	constexpr decltype(auto) Visit(VisitorType&& visitor) &
	{
		return VisitValue(*this, std::forward<VisitorType>(visitor));
	}

	template <typename VisitorType>
	constexpr decltype(auto) Visit(VisitorType&& visitor) const&
	{
		return VisitValue(*this, std::forward<VisitorType>(visitor));
	}

	template <typename VisitorType>
	constexpr decltype(auto) Visit(VisitorType&& visitor) &&
	{
		return VisitValue(std::move(*this), std::forward<VisitorType>(visitor));
	}

private:
	// The value of variant, of the type at Index, as an rvalue when variant
	// is one
	template <std::size_t Index, typename Self>
	static constexpr decltype(auto) ForwardValue(Self&& variant)
	{
		auto& value = Variant::Internals::GetMember<Index>(variant.m_Storage);
		if constexpr (std::is_lvalue_reference_v<Self>)
		{
			return value;
		}
		else
		{
			return std::move(value);
		}
	}

	template <typename Self, typename VisitorType>
	static constexpr decltype(auto) VisitValue(Self&& variant, VisitorType&& visitor)
	{
		return Variant::Internals::DispatchIndex<sizeof...(Types)>(variant.m_Index,
			[&]<std::size_t ActiveIndex>(std::integral_constant<std::size_t, ActiveIndex>) -> decltype(auto) {
				return std::forward<VisitorType>(visitor)(ForwardValue<ActiveIndex>(std::forward<Self>(variant)));
			});
	}

	// Storage holding a copy of other's value, or other's value moved if
	// other is an rvalue. Returned by value without being copied or moved
	// (C++17 guaranteed copy elision), since the union may have no copy or
	// move constructor.
	template <typename Self>
	static constexpr StorageType MakeStorageFrom(Self&& other)
	{
		return Variant::Internals::DispatchIndex<sizeof...(Types)>(other.m_Index,
			[&other]<std::size_t ActiveIndex>(std::integral_constant<std::size_t, ActiveIndex>) {
				return StorageType(std::in_place_index<ActiveIndex>, ForwardValue<ActiveIndex>(std::forward<Self>(other)));
			});
	}

	template <typename Self>
	constexpr void AssignFrom(Self&& other)
	{
		Variant::Internals::DispatchIndex<sizeof...(Types)>(other.m_Index,
			[&]<std::size_t ActiveIndex>(std::integral_constant<std::size_t, ActiveIndex>) {
				if (m_Index == ActiveIndex)
				{
					Variant::Internals::GetMember<ActiveIndex>(m_Storage) = ForwardValue<ActiveIndex>(std::forward<Self>(other));
				}
				else
				{
					ReplaceWithValue<ActiveIndex>(ForwardValue<ActiveIndex>(std::forward<Self>(other)));
				}
			});
	}

	// Like Replace, but value may be a part of the value it replaces, as in
	// `variant = Get<1>(variant)[0];`, which Replace would destroy before
	// reading it. So the new value is made first, then moved in. A type that
	// can't be moved is made in place, and value must not be part of the value.
	template <std::size_t Index, typename U>
	constexpr void ReplaceWithValue(U&& value)
	{
		if constexpr (std::is_move_constructible_v<TypeAt<Index>>)
		{
			TypeAt<Index> newValue(std::forward<U>(value));
			Replace<Index>(std::move(newValue));
		}
		else
		{
			Replace<Index>(std::forward<U>(value));
		}
	}

	// Destroys the value, then makes a new one of the type at Index. The
	// storage is destroyed and constructed again as a whole, rather than
	// constructing a member of it directly, because at compile time
	// compilers don't all allow constructing a member nested inside a union
	// whose active member is another one. noexcept: if making the new value
	// throws, the old one is already destroyed and the destructor would
	// destroy it again, so the program stops instead.
	template <std::size_t Index, typename... ArgTypes>
	constexpr void Replace(ArgTypes&&... args) noexcept
	{
		DestroyValue();
		std::destroy_at(std::addressof(m_Storage));
		std::construct_at(std::addressof(m_Storage), std::in_place_index<Index>, std::forward<ArgTypes>(args)...);
		m_Index = static_cast<unsigned char>(Index);
	}

	// Destroys the value but not the storage around it
	constexpr void DestroyValue()
	{
		Variant::Internals::DispatchIndex<sizeof...(Types)>(m_Index,
			[this]<std::size_t ActiveIndex>(std::integral_constant<std::size_t, ActiveIndex>) {
				std::destroy_at(std::addressof(Variant::Internals::GetMember<ActiveIndex>(m_Storage)));
			});
	}

	friend struct Variant::Internals::TAccess;

	StorageType m_Storage;
	unsigned char m_Index;
};

// Whether variant holds a value of type T: `HB::Holds<CString>(variant)`
template <typename T, typename... Types>
	requires Variant::Internals::OccursOnce<T, Types...>
constexpr bool Holds(TVariant<Types...> const& variant)
{
	return variant.GetIndex() == Variant::Internals::IndexOf<T, Types...>();
}

// The value of variant, of the type at Index: `HB::Get<1>(variant)`. Stops the
// program if it holds another type.
template <std::size_t Index, typename... Types>
	requires(Index < sizeof...(Types))
constexpr Variant::Internals::TypeAt<Index, Types...>& Get(TVariant<Types...>& variant)
{
	if (variant.GetIndex() != Index)
	{
		Abort();
	}
	return Variant::Internals::GetMember<Index>(Variant::Internals::TAccess::GetStorage(variant));
}

template <std::size_t Index, typename... Types>
	requires(Index < sizeof...(Types))
constexpr Variant::Internals::TypeAt<Index, Types...> const& Get(TVariant<Types...> const& variant)
{
	if (variant.GetIndex() != Index)
	{
		Abort();
	}
	return Variant::Internals::GetMember<Index>(Variant::Internals::TAccess::GetStorage(variant));
}

// On a temporary TVariant, moves the value out
template <std::size_t Index, typename... Types>
	requires(Index < sizeof...(Types))
constexpr Variant::Internals::TypeAt<Index, Types...> Get(TVariant<Types...>&& variant)
{
	return std::move(Get<Index>(variant));
}

// The value of variant, of type T: `HB::Get<CString>(variant)`. Stops the
// program if it holds another type.
template <typename T, typename... Types>
	requires Variant::Internals::OccursOnce<T, Types...>
constexpr T& Get(TVariant<Types...>& variant)
{
	return Get<Variant::Internals::IndexOf<T, Types...>()>(variant);
}

template <typename T, typename... Types>
	requires Variant::Internals::OccursOnce<T, Types...>
constexpr T const& Get(TVariant<Types...> const& variant)
{
	return Get<Variant::Internals::IndexOf<T, Types...>()>(variant);
}

template <typename T, typename... Types>
	requires Variant::Internals::OccursOnce<T, Types...>
constexpr T Get(TVariant<Types...>&& variant)
{
	return std::move(Get<Variant::Internals::IndexOf<T, Types...>()>(variant));
}

// A pointer to the value of variant if it is of the type at Index, or
// nullptr:
//
//     if (auto* text = HB::TryGet<1>(variant))
//     {
//         Use(*text);
//     }
template <std::size_t Index, typename... Types>
	requires(Index < sizeof...(Types))
constexpr Variant::Internals::TypeAt<Index, Types...>* TryGet(TVariant<Types...>& variant)
{
	return variant.GetIndex() == Index
		? std::addressof(Variant::Internals::GetMember<Index>(Variant::Internals::TAccess::GetStorage(variant)))
		: nullptr;
}

template <std::size_t Index, typename... Types>
	requires(Index < sizeof...(Types))
constexpr Variant::Internals::TypeAt<Index, Types...> const* TryGet(TVariant<Types...> const& variant)
{
	return variant.GetIndex() == Index
		? std::addressof(Variant::Internals::GetMember<Index>(Variant::Internals::TAccess::GetStorage(variant)))
		: nullptr;
}

// The pointer would outlive a temporary TVariant
template <std::size_t Index, typename... Types>
void TryGet(TVariant<Types...> const&& variant) = delete;

// A pointer to the value of variant if it is of type T, or nullptr
template <typename T, typename... Types>
	requires Variant::Internals::OccursOnce<T, Types...>
constexpr T* TryGet(TVariant<Types...>& variant)
{
	return TryGet<Variant::Internals::IndexOf<T, Types...>()>(variant);
}

template <typename T, typename... Types>
	requires Variant::Internals::OccursOnce<T, Types...>
constexpr T const* TryGet(TVariant<Types...> const& variant)
{
	return TryGet<Variant::Internals::IndexOf<T, Types...>()>(variant);
}

// The pointer would outlive a temporary TVariant
template <typename T, typename... Types>
void TryGet(TVariant<Types...> const&& variant) = delete;

// The comparison is a template outside the class, rather than a friend, so
// that neither side is converted to a TVariant to make it match: comparing a
// TVariant<int, CString> with 3 doesn't compile.

// Two TVariants are equal when they hold the same type and equal values
template <typename... Types>
	requires(Variant::Internals::EqualityComparableTo<Types, Types> && ...)
constexpr bool operator==(TVariant<Types...> const& a, TVariant<Types...> const& b)
{
	if (a.GetIndex() != b.GetIndex())
	{
		return false;
	}
	return Variant::Internals::DispatchIndex<sizeof...(Types)>(a.GetIndex(),
		[&a, &b]<std::size_t Index>(std::integral_constant<std::size_t, Index>) {
			return static_cast<bool>(Get<Index>(a) == Get<Index>(b));
		});
}

} // namespace HB
