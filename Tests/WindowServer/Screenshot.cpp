// SPDX-License-Identifier: BSD-2-Clause
// Saves the first output as a PPM image, after clicking at some points:
//   Screenshot file.ppm [x y]...
//   Screenshot file.ppm --alt-tab COUNT      while Alt is held
//   Screenshot file.ppm --right X Y          a right click
//   Screenshot file.ppm --hover X Y          long enough for a tooltip
//   Screenshot file.ppm --press CODE...      keys of input-event-codes.h, together
// Clicking needs WindowServer --allow-virtual-input and a 1280x720 output.
#include "TestClient.h"

#include <fstream>
#include <linux/input-event-codes.h>

int main(int argc, char** argv)
{
    if (argc < 2 || (argc % 2 && std::string_view(argv[2]) != "--press" && std::string_view(argv[2]) != "--right" && std::string_view(argv[2]) != "--hover"))
        return 2;
    Vitre32::Test::Client client;
    if (argc > 2)
        client.StartInput();
    bool const altTab = argc == 4 && std::string_view(argv[2]) == "--alt-tab";
    if (altTab) {
        client.Key(KEY_LEFTALT, true);
        for (int i = 0; i < std::atoi(argv[3]); ++i)
            client.Shortcut({ KEY_TAB });
    }
    bool const press = argc > 3 && std::string_view(argv[2]) == "--press";
    if (press) {
        std::vector<std::uint32_t> keys;
        for (int i = 3; i < argc; ++i)
            keys.push_back(std::uint32_t(std::atoi(argv[i])));
        client.Shortcut(keys);
        ::usleep(300000);
    }
    bool const hover = argc == 5 && std::string_view(argv[2]) == "--hover";
    if (hover) {
        client.MovePointer(std::atoi(argv[3]) - 1, std::atoi(argv[4]));
        client.Sync();
        client.MovePointer(std::atoi(argv[3]), std::atoi(argv[4]));
        client.Sync();
        ::usleep(1200000);
    }
    bool const right = argc == 5 && std::string_view(argv[2]) == "--right";
    if (right) {
        client.Click(std::atoi(argv[3]), std::atoi(argv[4]), BTN_RIGHT);
        ::usleep(500000);
    }
    for (int i = 2; i < argc && !altTab && !press && !right && !hover; i += 2) {
        client.Click(std::atoi(argv[i]), std::atoi(argv[i + 1]), BTN_LEFT);
        ::usleep(700000); // for other programs to react
        client.Sync();
    }
    auto const image = client.Screenshot();
    std::ofstream out(argv[1], std::ios::binary);
    out << "P6\n" << image->width << ' ' << image->height << "\n255\n";
    for (int i = 0; i < image->width * image->height; ++i) {
        auto const pixel = image->pixels[i];
        out.put(char(pixel >> 16)).put(char(pixel >> 8)).put(char(pixel));
    }
    return out ? 0 : 1;
}
