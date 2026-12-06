#include "skeet/text_ellipsis.hpp"
#include <cassert>
int main() {
    using skeet::ui::single_line_ellipsis;
    auto width = [](char16_t) { return 1; };
    assert(single_line_ellipsis(u"One, Two", 20, width) == u"One, Two");
    assert(single_line_ellipsis(u"One, Two, Three", 10, width) == u"One, T...");
    assert(single_line_ellipsis(u"A\nB", 10, width) == u"A B");
    assert(single_line_ellipsis(u"Long selection", 3, width).empty());
    assert(single_line_ellipsis(u"Long selection", 0, width).empty());
    assert(single_line_ellipsis(u"A\U0001F600BCDE", 6, width) == u"A...");
}
