// A summon over both DS screens lies in the window exactly where the battle's 16:9 picture lies (dev_window_scene.hpp).
#include "dev_window_scene.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1); \
        } \
    } while (0)

int main() {
    viewer_scene::View view;
    CHECK(!view.is_shown());
    std::vector<uint32_t> pixels(684 * 384, 0x123456);
    view.set(pixels.data(), 684, 384);
    CHECK(view.is_shown() && view.width() == 684 && view.height() == 384 && view.pixels()[684 * 384 - 1] == 0x123456);
    const int sizes[][2] = {{1920, 1080}, {1280, 720}, {1920, 1200}, {1366, 768}, {684, 384}, {2560, 1080}};
    for (const auto& size : sizes) {
        const viewer_layout::Rect scene = view.place(size[0], size[1]);
        const viewer_layout::Rect battle = viewer_hud::wide_box(size[0], size[1], 342);
        CHECK(scene.x == battle.x && scene.y == battle.y && scene.w == battle.w && scene.h == battle.h);
    }
    view.set(nullptr, 0, 0); // the first picture after it
    CHECK(!view.is_shown());
    std::printf("window scene: ok\n");
    return 0;
}
