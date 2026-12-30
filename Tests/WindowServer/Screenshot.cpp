// SPDX-License-Identifier: BSD-2-Clause
// Saves the first output as a PPM image, after clicking at some points:
//   Screenshot file.ppm [x y]...
//   Screenshot file.ppm --alt-tab COUNT [MILLISECONDS]      while Alt is held, after that time
//   Screenshot file.ppm --flip-3d COUNT      after Tab that often, while the Windows key is held
//   Screenshot file.ppm --right X Y          a right click
//   Screenshot file.ppm --hover X Y          long enough for a tooltip
//   Screenshot file.ppm --drag X Y DX DY     by so many pixels
//   Screenshot file.ppm --hold X Y DX DY     the same, with eight pictures before it lets go
//   Screenshot file.ppm --press CODE...      keys of input-event-codes.h, together
//   Screenshot file.ppm --frames [X Y]... X Y       eight pictures below each other, with
//                                            the cursor, during the 200 ms after a click
//   Screenshot directory --script            does what it reads, a line for each step:
//                                            screen WIDTH HEIGHT if it isn't 1280x720, move X Y, down, up, right X Y, key CODE...,
//                                            wait MILLISECONDS, shot NAME, film NAME COUNT PAUSE
// Clicking needs WindowServer --allow-virtual-input and a 1280x720 output.
#include "TestClient.h"

#include <fstream>
#include <iostream>
#include <sstream>
#include <span>
#include <linux/input-event-codes.h>

static bool Save(std::string const& path, Vitre::Test::Client& client)
{
    auto const image = client.Screenshot(true);
    std::string pixels;
    pixels.reserve(std::size_t(image->width) * std::size_t(image->height) * 3);
    for (auto const pixel : std::span(image->pixels, std::size_t(image->width) * std::size_t(image->height)))
        pixels.append({ char(pixel >> 16), char(pixel >> 8), char(pixel) });
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << image->width << ' ' << image->height << "\n255\n" << pixels;
    return bool(out);
}

static int RunScript(std::string const& directory)
{
    Vitre::Test::Client client;
    client.StartInput();
    int width = 1280;
    int height = 720;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream words(line);
        std::string step;
        std::string name;
        int x = 0;
        int y = 0;
        words >> step;
        auto const place = [&] {
            x = (x * 1280 + 640) / width;
            y = (y * 720 + 360) / height;
        };
        if (step == "screen" && words >> width >> height) {
            continue;
        } else if (step == "move" && words >> x >> y) {
            place();
            client.MovePointer(x, y);
        } else if (step == "down" || step == "up") {
            client.Button(BTN_LEFT, step == "down");
        } else if (step == "right" && words >> x >> y) {
            place();
            client.Click(x, y, BTN_RIGHT);
        } else if (step == "key") {
            std::vector<std::uint32_t> keys;
            for (std::uint32_t key = 0; words >> key;)
                keys.push_back(key);
            client.Shortcut(keys);
        } else if (step == "wait" && words >> x) {
            ::usleep(useconds_t(x) * 1000);
        } else if (step == "shot" && words >> name) {
            if (!Save(directory + '/' + name + ".ppm", client))
                return 1;
        } else if (step == "film" && words >> name >> x >> y) {
            for (int i = 0; i < x; ++i) {
                if (!Save(directory + '/' + name + (i < 10 ? "0" : "") + std::to_string(i) + ".ppm", client))
                    return 1;
                ::usleep(useconds_t(y) * 1000);
            }
        } else if (!step.empty()) {
            std::cerr << "What is this: " << line << '\n';
            return 2;
        }
        client.Sync();
    }
    return 0;
}

int main(int argc, char** argv)
{
    // An option in place of the file would become the name of one.
    if (argc < 2 || argv[1][0] == '-')
        return 2;
    if (argc == 3 && std::string_view(argv[2]) == "--script")
        return RunScript(argv[1]);
    if (argc % 2 && std::string_view(argv[2]) != "--alt-tab" && std::string_view(argv[2]) != "--press" && std::string_view(argv[2]) != "--right" && std::string_view(argv[2]) != "--hover" && std::string_view(argv[2]) != "--frames" && std::string_view(argv[2]) != "--drag" && std::string_view(argv[2]) != "--hold")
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
    bool const altTab = (argc == 4 || argc == 5) && std::string_view(argv[2]) == "--alt-tab";
    bool const flip3D = argc == 4 && std::string_view(argv[2]) == "--flip-3d";
    if (altTab || flip3D) {
        client.Key(altTab ? KEY_LEFTALT : KEY_LEFTMETA, true);
        for (int i = 0; i < std::atoi(argv[3]); ++i)
            client.Shortcut({ KEY_TAB });
        if (flip3D || argc == 5)
            ::usleep(argc == 5 ? useconds_t(std::atoi(argv[4])) * 1000 : 700000);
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
