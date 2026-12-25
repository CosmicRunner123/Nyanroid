// Luca System's drawing on made-up pictures; needs an OpenGL ES context (render_tests.cpp makes one, or says that it
// can't).

#include "check.hpp"

namespace luca_tests {
void renderTests();
}

int main() {
    luca_tests::renderTests();
    if (luca_tests::failures) {
        std::printf("%d check(s) failed\n", luca_tests::failures);
        return 1;
    }
    std::printf("Luca System's drawing tests are done\n");
    return 0;
}
