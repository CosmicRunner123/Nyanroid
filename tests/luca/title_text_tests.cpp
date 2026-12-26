// shownTitle(): the expected texts are what Kanon.exe's own function (0x1402fdf80) made of the same made-up ones in the
// interpreter (private/tools/luca/emu/title-text).
#include <string>

#include "check.hpp"
#include "nyan/luca/title_text.hpp"

namespace luca_tests {

void titleTextTests() {
    using nyan::luca::shownTitle;
    CHECK(shownTitle(u"a[b]c{d}e", 0) == u"abce");
    CHECK(shownTitle(u"a[b]c{d}e", 1) == u"acde");
    CHECK(shownTitle(u"x$dy$C(1)z$a(2)[3]{w}$S(4)", 1) == u"x yzw$S(4)");
    CHECK(shownTitle(u"x$Dy$c(1)z$A(2)[3]{w}$s(4))", 2) == u"x yzw)");
    CHECK(shownTitle(u"a{b}c{d}e}f", 0) == u"ace}f");  // the shortest piece each time
    CHECK(shownTitle(u"a$C(b", 1) == u"a$C(b");        // never closed: it stays
    CHECK(shownTitle(u"a[b]c{d}e", 5) == u"a[b]c{d}e");
    CHECK(shownTitle(u"", 2) == u"");
}

}  // namespace luca_tests
