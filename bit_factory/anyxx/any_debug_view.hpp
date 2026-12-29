#pragma once

#include <bit_factory/anyxx/any_access.hpp>
#include <bit_factory/anyxx/any_concept.hpp>
#include <bit_factory/anyxx/v_table_data.hpp>

namespace anyxx::debug {

struct any_debug_view {
  const std::type_info* type_info = nullptr;
  const void* proxy_ptr = nullptr;
  const void* v_table_ptr = nullptr;
};

template <is_any Any>
  requires Any::is_dyn && is_type_info_v_table<typename Any::v_table_t>
inline any_debug_view inspect_any(const Any& any_) {
  auto* v_table = get_v_table(any_);
  return any_debug_view{v_table ? v_table->type_info_ : nullptr,
						get_proxy_ptr_const(any_), v_table};
}

template <is_any Any>
  requires Any::is_dyn && (!is_type_info_v_table<typename Any::v_table_t>)
inline any_debug_view inspect_any(const Any& any_) {
  auto* v_table = get_v_table(any_);
  return any_debug_view{nullptr, get_proxy_ptr_const(any_), v_table};
}

template <typename T>
inline const T* try_cast(const any_debug_view& view) {
  if (!view.proxy_ptr || !view.type_info) return nullptr;
  if (*view.type_info != typeid(T)) return nullptr;
  return static_cast<const T*>(view.proxy_ptr);
}

template <typename T>
inline T* try_cast(any_debug_view& view) {
  return const_cast<T*>(try_cast<T>(const_cast<const any_debug_view&>(view)));
}

}  // namespace anyxx::debug
