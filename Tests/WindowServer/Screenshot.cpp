// SPDX-License-Identifier: BSD-2-Clause
// Saves the first output as a PPM image, after clicking at some points:
//   Screenshot file.ppm [x y]...
// Clicking needs WindowServer --allow-virtual-input and a 1280x720 output.
#include "TestClient.h"

#include <fstream>
#include <linux/input-event-codes.h>

int main(int argc, char** argv)
{
    if (argc < 2 || argc % 2)
        return 2;
    Serene::Test::Client client;
    if (argc > 2)
        client.StartInput();
    for (int i = 2; i < argc; i += 2) {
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
