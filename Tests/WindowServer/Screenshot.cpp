// SPDX-License-Identifier: BSD-2-Clause
// Saves the first output as a PPM image, after clicking at some points:
//   Screenshot file.ppm [x y]...
//   Screenshot file.ppm --alt-tab COUNT      while Alt is held
//   Screenshot file.ppm --flip-3d COUNT      after Tab that often, while the Windows key is held
//   Screenshot file.ppm --right X Y          a right click
//   Screenshot file.ppm --hover X Y          long enough for a tooltip
//   Screenshot file.ppm --drag X Y DX DY     by so many pixels
//   Screenshot file.ppm --hold X Y DX DY     the same, with eight pictures before it lets go
//   Screenshot file.ppm --press CODE...      keys of input-event-codes.h, together
//   Screenshot file.ppm --frames [X Y]... X Y       eight pictures below each other, with
//                                            the cursor, during the 200 ms after a click
// Clicking needs WindowServer --allow-virtual-input and a 1280x720 output.
#include "TestClient.h"

#include <fstream>
#include <span>
#include <linux/input-event-codes.h>

int main(int argc, char** argv)
{
    if (argc < 2 || (argc % 2 && std::string_view(argv[2]) != "--press" && std::string_view(argv[2]) != "--right" && std::string_view(argv[2]) != "--hover" && std::string_view(argv[2]) != "--frames" && std::string_view(argv[2]) != "--drag" && std::string_view(argv[2]) != "--hold"))
        return 2;
    Vitre::Test::Client client;
    if (argc > 2)
        client.StartInput();
    auto const save = [&] {
        std::ofstream out(argv[1], std::ios::binary);
        out << "P6\n1280 5760\n255\n";
        for (int i = 0; i < 8; ++i) {
            auto const frame = client.Screenshot(true);
            for (auto const pixel : std::span(frame->pixels, 1280 * 720))
                out.put(char(pixel >> 16)).put(char(pixel >> 8)).put(char(pixel));
            ::usleep(25000);
        }
        return bool(out);
    };
    if (argc >= 5 && std::string_view(argv[2]) == "--frames") {
        for (int i = 3; i + 1 < argc; i += 2) {
            client.Click(std::atoi(argv[i]), std::atoi(argv[i + 1]), BTN_LEFT);
            if (i + 3 < argc)
                ::usleep(700000);
        }
        return save() ? 0 : 1;
    }
    bool const hold = argc == 7 && std::string_view(argv[2]) == "--hold";
    bool const drag = hold || (argc == 7 && std::string_view(argv[2]) == "--drag");
    if (drag) {
        client.MovePointer(std::atoi(argv[3]), std::atoi(argv[4]));
        client.Button(BTN_LEFT, true);
        // In steps, as programs only begin to drag after the first one
        int const x = std::atoi(argv[5]);
        int const y = std::atoi(argv[6]);
        for (int i = 0; i < 10; ++i) {
            client.MovePointerBy(x * (i + 1) / 10 - x * i / 10, y * (i + 1) / 10 - y * i / 10);
            client.Sync();
            ::usleep(i == 0 ? 200000 : 20000);
        }
        if (hold) {
            ::usleep(20000);
            save();
        }
        client.Button(BTN_LEFT, false);
        client.Sync();
        if (hold)
            return 0;
        ::usleep(300000);
    }
    bool const altTab = argc == 4 && std::string_view(argv[2]) == "--alt-tab";
    bool const flip3D = argc == 4 && std::string_view(argv[2]) == "--flip-3d";
    if (altTab || flip3D) {
        client.Key(altTab ? KEY_LEFTALT : KEY_LEFTMETA, true);
        for (int i = 0; i < std::atoi(argv[3]); ++i)
            client.Shortcut({ KEY_TAB });
        if (flip3D)
            ::usleep(700000);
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
    for (int i = 2; i < argc && !altTab && !flip3D && !press && !right && !hover && !drag; i += 2) {
        client.Click(std::atoi(argv[i]), std::atoi(argv[i + 1]), BTN_LEFT);
        ::usleep(700000); // for other programs to react
        client.Sync();
    }
    auto const image = client.Screenshot();
    if (altTab || flip3D) {
        client.Key(altTab ? KEY_LEFTALT : KEY_LEFTMETA, false);
        client.Sync();
    }
    std::ofstream out(argv[1], std::ios::binary);
    out << "P6\n" << image->width << ' ' << image->height << "\n255\n";
    for (int i = 0; i < image->width * image->height; ++i) {
        auto const pixel = image->pixels[i];
        out.put(char(pixel >> 16)).put(char(pixel >> 8)).put(char(pixel));
    }
    return out ? 0 : 1;
}
