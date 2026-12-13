#pragma once

#if defined(__APPLE__) && defined(__cplusplus)
#include <functional>
#include <ranges>

#if !defined(__cpp_lib_move_only_function)
#include <std23/move_only_function.h>
namespace std { using ::std23::move_only_function; }
#endif

#if !defined(__cpp_lib_ranges_join_with)
#include <range/v3/view/join.hpp>
namespace std::ranges::views { inline constexpr auto& join_with = ::ranges::views::join; }
#endif
#endif
