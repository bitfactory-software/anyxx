#include <algorithm>
#include <bit_factory/anyxx.hpp>
#include <bit_factory/anyxx/anys/ranges.hpp>
#include <catch2/catch_test_macros.hpp>
#include <list>
#include <ranges>
#include <vector>

namespace xx = anyxx;

static_assert(xx::is_in_dll_mode);

class container {
  std::vector<int> v{1, 2, 3, 4, 5};
  std::list<int> l{1, 2, 3, 4, 5};
  int s{1};

 public:
  xx::any<xx::view, xx::bidirectional, int const, int const&> get_view(
      [[maybe_unused]] int i) {
    if (i == 0) {
      return v;
    } else if (i == 1) {
      return l;
    } else {
      return std::views::single(s);
    }
  };
};
// [slide]

static_assert(std::ranges::bidirectional_range<
              xx::any<xx::view, xx::bidirectional, int const, int const&>>);
static_assert(std::ranges::view<
              xx::any<xx::view, xx::bidirectional, int const, int const&>>);

TEST_CASE("talk_23_5_any_view") {
  using namespace std::views;
  container c;
  for (auto i : iota(0, 3)) {
    auto v = c.get_view(i);
    auto it = v.begin();
    ++it;
    --it;
    CHECK(*it == 1);
    CHECK(it == v.begin());
    if (i < 2) {
      CHECK(++it != v.end());
    } else {
      CHECK(++it == v.end());
    }
    CHECK(!v.empty());
    CHECK(v.front() == 1);
    CHECK((v | std::views::take(1)).front() == 1);
    if (i == 2) {
      CHECK(std::ranges::fold_right(v | std::views::take(1), 0, std::plus{}) ==
            1);
    } else {
      CHECK(std::ranges::fold_right(v | std::views::drop(1), 0, std::plus{}) ==
            14);
    }
  }
}
