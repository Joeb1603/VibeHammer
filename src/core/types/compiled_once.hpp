#pragma once

// Big variants whose copy, move, destruction and comparison are compiled once, in one .cpp, instead of in every file
// that copies one (2026-12-26, D-290).
//
// libstdc++ builds a std::variant's copy and move constructors from a recursive union with a constructor per
// alternative and level: a variant of N alternatives instantiates about N * N / 2 functions, 8,600 for the 131 events.
// Every file that copies, moves or destroys such a variant (a std::vector<GameEvent> pushed back, a GameState copied)
// generated all of them again, which was about half the build. A type declared with WH40K_VARIANT_COMPILED_ONCE is the
// variant with those members declared, and WH40K_DEFINE_VARIANT_COMPILED_ONCE in one .cpp defines them, so every other
// file calls them instead.
//
// The type is used as the variant is: it converts from each alternative and is assigned one, and std::visit, std::get,
// std::get_if and std::holds_alternative take it (a class derived from a variant: P2162). `::Variant` names the
// variant itself, for std::variant_size_v and std::variant_alternative_t.

#include <type_traits>
#include <variant>

#define WH40K_VARIANT_COMPILED_ONCE(Name, Base)                                                            \
    struct Name : Base {                                                                                   \
        using Variant = Base;                                                                              \
        using Base::Base;                                                                                  \
        using Base::operator=;                                                                             \
        Name();                                                                                            \
        Name(const Name&);                                                                                 \
        Name(Name&&) noexcept(std::is_nothrow_move_constructible_v<Base>);                                 \
        Name& operator=(const Name&);                                                                      \
        Name& operator=(Name&&) noexcept(std::is_nothrow_move_assignable_v<Base>);                         \
        ~Name();                                                                                           \
        friend bool operator==(const Name&, const Name&);                                                  \
    }

#define WH40K_DEFINE_VARIANT_COMPILED_ONCE(Name, Base)                                                     \
    Name::Name() = default;                                                                                \
    Name::Name(const Name&) = default;                                                                     \
    Name::Name(Name&&) noexcept(std::is_nothrow_move_constructible_v<Base>) = default;                     \
    Name& Name::operator=(const Name&) = default;                                                          \
    Name& Name::operator=(Name&&) noexcept(std::is_nothrow_move_assignable_v<Base>) = default;             \
    Name::~Name() = default;                                                                               \
    bool operator==(const Name& a, const Name& b) { return static_cast<const Base&>(a) == static_cast<const Base&>(b); }
