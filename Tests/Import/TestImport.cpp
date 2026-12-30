// SPDX-License-Identifier: BSD-2-Clause
#include "TestHarness.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreImport/BitmapFont.h>
#include <LibVitreImport/Character.h>
#include <LibVitreImport/FontWidths.h>
#include <LibVitreImport/Image.h>
#include <LibVitreImport/Importer.h>
#include <LibVitreImport/OldStyle.h>
#include <LibVitreImport/ProgramDetails.h>
#include <LibVitreImport/RegistryHive.h>
#include <LibVitreImport/ResourcePatcher.h>
#include <LibVitreImport/ResourceWriter.h>
#include <LibVitreImport/Scheme.h>
#include <LibVitreImport/SevenZip.h>
#include <LibVitreImport/Share.h>
#include <LibVitreImport/Shortcut.h>
#include <LibVitreImport/Texts.h>
#include <LibVitreImport/VisualStyle.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreTheme/Theme.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <sys/stat.h>
#include <unistd.h>

using namespace Vitre::Import;
using PE = PortableExecutable;

namespace {

struct Writer {
    std::vector<std::uint8_t> data;
    Writer& U8(unsigned v)
    {
        data.push_back(std::uint8_t(v));
        return *this;
    }
    Writer& U16(unsigned v) { return U8(v & 255).U8(v >> 8 & 255); }
    Writer& U32(std::uint32_t v) { return U16(v & 0xffff).U16(v >> 16); }
    Writer& Text(std::string_view text)
    {
        for (char const c : text)
            U8(std::uint8_t(c));
        return *this;
    }
    Writer& Wide(std::string_view text, std::size_t units)
    {
        for (std::size_t i = 0; i < units; ++i)
            U16(i < text.size() ? std::uint8_t(text[i]) : 0);
        return *this;
    }
    Writer& Add(std::vector<std::uint8_t> const& other)
    {
        data.insert(data.end(), other.begin(), other.end());
        return *this;
    }
    void Put32(std::size_t at, std::uint32_t v)
    {
        for (int i = 0; i < 4; ++i)
            data[at + std::size_t(i)] = std::uint8_t(v >> 8 * i);
    }
    Writer& PadTo(std::size_t size)
    {
        data.resize(std::max(size, data.size()));
        return *this;
    }
};

// 2x2 pixels in four bits: red, green / blue, transparent.
std::vector<std::uint8_t> SmallIcon()
{
    Writer w;
    w.U32(40).U32(2).U32(4).U16(1).U16(4).U32(0).U32(0).U32(0).U32(0).U32(4).U32(0);
    w.U32(0x000000).U32(0xff0000).U32(0x00ff00).U32(0x0000ff);
    w.U8(0x30).U8(0).U8(0).U8(0); // the bottom row comes first
    w.U8(0x12).U8(0).U8(0).U8(0);
    w.U8(0x40).U8(0).U8(0).U8(0); // the mask
    w.U8(0x00).U8(0).U8(0).U8(0);
    return w.data;
}

std::vector<std::uint8_t> SmallCursorFile()
{
    auto const icon = SmallIcon();
    Writer w;
    w.U16(0).U16(2).U16(1);
    w.U8(2).U8(2).U8(0).U8(0).U16(1).U16(0).U32(std::uint32_t(icon.size())).U32(22);
    return w.Add(icon).data;
}

// A program with one icon, whose group is called 7, and one bitmap called "HI".
std::vector<std::uint8_t> SmallProgram(std::vector<std::uint8_t> const* version = nullptr)
{
    static constexpr std::uint32_t address = 0x1000;
    static constexpr std::uint32_t offset = 0x200;
    struct Resource {
        std::uint32_t type;
        std::uint32_t id; // 0: "HI"
        std::vector<std::uint8_t> data;
    };
    Writer group;
    group.U16(0).U16(1).U16(1).U8(2).U8(2).U8(0).U8(0).U16(1).U16(4).U32(std::uint32_t(SmallIcon().size())).U16(3);
    Writer bitmap;
    bitmap.U32(40).U32(1).U32(1).U16(1).U16(24).U32(0).U32(0).U32(0).U32(0).U32(0).U32(0).U8(0x33).U8(0x22).U8(0x11).U8(0);
    std::vector<Resource> resources { { PE::Bitmap, 0, bitmap.data }, { PE::Icon, 3, SmallIcon() }, { PE::GroupIcon, 7, group.data } };

    if (version)
        resources.push_back({ PE::Version, 1, *version });

    // The directory, then each type's and name's, the entries, the name and the data.
    Writer r;
    auto const count = std::uint32_t(resources.size());
    std::uint32_t const types = 16 + 8 * count;
    std::uint32_t const names = types + 24 * count;
    std::uint32_t const entries = names + 24 * count;
    std::uint32_t const text = entries + 16 * count;
    r.U32(0).U32(0).U32(0).U16(0).U16(count);
    for (std::uint32_t i = 0; i < count; ++i)
        r.U32(resources[i].type).U32((types + 24 * i) | 0x80000000);
    for (std::uint32_t i = 0; i < count; ++i)
        r.U32(0).U32(0).U32(0).U16(resources[i].id ? 0 : 1).U16(resources[i].id ? 1 : 0).U32(resources[i].id ? resources[i].id : text | 0x80000000).U32((names + 24 * i) | 0x80000000);
    for (std::uint32_t i = 0; i < count; ++i)
        r.U32(0).U32(0).U32(0).U16(0).U16(1).U32(1033).U32(entries + 16 * i);
    std::uint32_t data = text + 8;
    for (auto const& resource : resources) {
        r.U32(address + data).U32(std::uint32_t(resource.data.size())).U32(0).U32(0);
        data += std::uint32_t(resource.data.size());
    }
    r.U16(2).Wide("HI", 2).U16(0);
    for (auto const& resource : resources)
        r.Add(resource.data);

    Writer w;
    w.Text("MZ").PadTo(0x3c).U32(0x40);
    w.U32(0x4550).U16(0x14c).U16(1).U32(0).U32(0).U32(0).U16(224).U16(0);
    std::size_t const optional = w.data.size();
    w.U16(0x10b).PadTo(optional + 92).U32(16).PadTo(optional + 224);
    w.Put32(optional + 96 + 16, address);
    w.Text(".rsrc").PadTo(optional + 224 + 8).U32(std::uint32_t(r.data.size())).U32(address).U32(std::uint32_t(r.data.size())).U32(offset).PadTo(offset);
    return w.Add(r.data).data;
}

// A library with these resources, of which each can have a name or a number.
struct NamedResource {
    PE::Name type;
    PE::Name name;
    std::vector<std::uint8_t> data;
};
std::vector<std::uint8_t> Library(std::vector<NamedResource> const& resources)
{
    static constexpr std::uint32_t address = 0x1000;
    static constexpr std::uint32_t offset = 0x200;
    auto const count = std::uint32_t(resources.size());
    std::uint32_t const names = 16 + 8 * count;
    std::uint32_t const languages = names + 24 * count;
    std::uint32_t const entries = languages + 24 * count;
    std::uint32_t const texts = entries + 16 * count;
    Writer text;
    auto const reference = [&](PE::Name const& name) {
        if (name.text.empty())
            return name.id;
        auto const at = texts + std::uint32_t(text.data.size());
        text.U16(unsigned(name.text.size())).Wide(name.text, name.text.size());
        return at | 0x80000000;
    };
    Writer directory, second, third, table;
    directory.U32(0).U32(0).U32(0).U16(0).U16(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        directory.U32(reference(resources[i].type)).U32((names + 24 * i) | 0x80000000);
        second.U32(0).U32(0).U32(0).U16(0).U16(1).U32(reference(resources[i].name)).U32((languages + 24 * i) | 0x80000000);
        third.U32(0).U32(0).U32(0).U16(0).U16(1).U32(1033).U32(entries + 16 * i);
    }
    std::uint32_t data = texts + std::uint32_t(text.data.size());
    for (auto const& resource : resources) {
        table.U32(address + data).U32(std::uint32_t(resource.data.size())).U32(0).U32(0);
        data += std::uint32_t(resource.data.size());
    }
    Writer r;
    r.Add(directory.data).Add(second.data).Add(third.data).Add(table.data).Add(text.data);
    for (auto const& resource : resources)
        r.Add(resource.data);
    Writer w;
    w.Text("MZ").PadTo(0x3c).U32(0x40);
    w.U32(0x4550).U16(0x14c).U16(1).U32(0).U32(0).U32(0).U16(224).U16(0);
    std::size_t const optional = w.data.size();
    w.U16(0x10b).PadTo(optional + 92).U32(16).PadTo(optional + 224);
    w.Put32(optional + 96 + 16, address);
    w.Text(".rsrc").PadTo(optional + 224 + 8).U32(std::uint32_t(r.data.size())).U32(address).U32(std::uint32_t(r.data.size())).U32(offset).PadTo(offset);
    return w.Add(r.data).data;
}

// A visual style of one color and size, with a button of 2x1 pixels: one is
// green, and one transparent.
std::vector<std::uint8_t> SmallStyle(std::string const& settings)
{
    auto const wide = [](std::string const& text) { return Writer().Wide(text, text.size() + 1).data; };
    Writer bitmap;
    bitmap.U32(40).U32(2).U32(1).U16(1).U16(24).U32(0).U32(0).U32(0).U32(0).U32(0).U32(0).U8(0).U8(0x80).U8(0).U8(0xff).U8(0).U8(0xff).U16(0);
    return Library({ { { 0, "FILERESNAMES" }, { 1, {} }, wide("NORMALBLUE_INI") }, { { 0, "COLORNAMES" }, { 1, {} }, wide("NormalColor") }, { { 0, "SIZENAMES" }, { 1, {} }, wide("NormalSize") },
        { { 0, "TEXTFILE" }, { 0, "NORMALBLUE_INI" }, wide(settings) }, { { 0, "TEXTFILE" }, { 0, "THEMES_INI" }, wide("[documentation]\nDisplayName = ../Nice\n") }, { { PE::Bitmap, {} }, { 0, "BLUE_BUTTON_BMP" }, bitmap.data } });
}

std::vector<std::uint8_t> SmallAnimation()
{
    auto const cursor = SmallCursorFile();
    Writer frames;
    frames.Text("fram");
    for (int i = 0; i < 2; ++i)
        frames.Text("icon").U32(std::uint32_t(cursor.size())).Add(cursor);
    Writer w;
    w.Text("RIFF").U32(0).Text("ACON");
    w.Text("anih").U32(36).U32(36).U32(2).U32(3).U32(0).U32(0).U32(0).U32(0).U32(6).U32(1);
    w.Text("rate").U32(12).U32(6).U32(30).U32(60);
    w.Text("seq ").U32(12).U32(0).U32(1).U32(0);
    w.Text("LIST").U32(std::uint32_t(frames.data.size())).Add(frames.data);
    return w.data;
}

std::vector<std::uint8_t> SmallScheme()
{
    auto const font = [](Writer& w, char const* name, int height, unsigned weight) {
        w.U32(std::uint32_t(height)).U32(0).U32(0).U32(0).U32(weight).U32(0).U32(0).Wide(name, 32);
    };
    Writer w;
    w.U16(2).U16(0).U32(3).U32(1).U32(13).U32(14).U32(18).U32(19);
    font(w, "Tahoma", -11, 700);
    w.U32(12).U32(13);
    font(w, "Tahoma", -11, 700);
    w.U32(18).U32(20);
    for (int i = 0; i < 4; ++i)
        font(w, "Tahoma", -11, 400);
    for (std::uint32_t i = 0; i < 29; ++i)
        w.U32(0x030201 * (i + 1));
    return w.data;
}

template<typename F>
bool Throws(F const& f)
{
    try {
        f();
    } catch (Error const&) {
        return true;
    }
    return false;
}

// Whatever comes out, it must be an image or an Error, and not a crash.
template<typename F>
void Mistreat(std::vector<std::uint8_t> const& good, F const& read)
{
    auto const attempt = [&](std::vector<std::uint8_t> const& data) {
        try {
            read(data);
        } catch (Error const&) {
        }
    };
    for (std::size_t size = 0; size < good.size(); ++size)
        attempt({ good.begin(), good.begin() + std::ptrdiff_t(size) });
    std::mt19937 random(1);
    for (int i = 0; i < 3000; ++i) {
        auto bad = good;
        for (unsigned n = 1 + random() % 4; n > 0; --n)
            bad[random() % bad.size()] = std::uint8_t(random() % 3 ? random() : 0xff);
        attempt(bad);
    }
}

void ReadEverything(std::vector<std::uint8_t> const& data)
{
    PE const program(data);
    for (auto const& name : program.Names({ PE::GroupIcon, {} }))
        ReadGroup(program, name, false);
    for (auto const& name : program.Names({ PE::Bitmap, {} }))
        ReadDib(*program.Find({ PE::Bitmap, {} }, name));
}

}

TEST(ReadsWhatProgramsSay)
{
    // Every entry begins at a multiple of four.
    auto const entry = [](char const* key, bool isText, std::vector<std::uint8_t> const& value, std::vector<std::vector<std::uint8_t>> const& children) {
        Writer w;
        w.U16(0).U16(std::uint16_t(value.size() / (isText ? 2 : 1))).U16(isText).Wide(key, std::strlen(key) + 1);
        auto const align = [&] { w.PadTo((w.data.size() + 3) & ~std::size_t(3)); };
        align();
        w.Add(value);
        for (auto const& child : children) {
            align();
            w.Add(child);
        }
        w.data[0] = std::uint8_t(w.data.size());
        w.data[1] = std::uint8_t(w.data.size() >> 8);
        return w.data;
    };
    auto const text = [&](char const* key, char const* value) {
        Writer w;
        return entry(key, true, w.Wide(value, std::strlen(value) + 1).data, {});
    };
    Writer numbers;
    numbers.U32(0xfeef04bd).U32(0x10000).U32(0x00010002).U32(0x00030004).U32(0x00050000).U32(7).PadTo(52);
    auto const version = entry("VS_VERSION_INFO", false, numbers.data,
        { entry("StringFileInfo", true, {}, { entry("040904b0", true, {}, { text("ProductName", "Tiny"), text("FileDescription", "Does nothing") }) }) });

    auto const program = SmallProgram(&version);
    auto const details = ReadProgramDetails(program);
    CHECK(details && details->format == ProgramDetails::Format::Windows);
    CHECK(details->bits == 32 && details->machine == "x86");
    CHECK(details->fileVersion == "1.2.3.4" && details->productVersion == "5.0.0.7");
    CHECK(details->Version("ProductName") == "Tiny");
    CHECK(details->Version("FileDescription") == "Does nothing");
    CHECK(details->Version("Comments").empty());
    Mistreat(program, [](auto const& data) { ReadProgramDetails(data); });

    // This one, on systems that use the same format.
    std::ifstream file("/proc/self/exe", std::ios::binary);
    std::vector<std::uint8_t> const self(std::istreambuf_iterator<char>(file), {});
    if (!self.empty()) {
        auto const own = ReadProgramDetails(self);
        CHECK(own && own->format == ProgramDetails::Format::Elf);
        CHECK(own->bits == int(sizeof(void*)) * 8);
        CHECK(own->kind == ProgramDetails::Kind::Console && !own->isStatic);
        CHECK(!own->interpreter.empty());
        CHECK(std::any_of(own->libraries.begin(), own->libraries.end(), [](auto const& name) { return name.starts_with("libc."); }));
        // Only its beginning matters for most, and all of it would take long.
        std::vector<std::uint8_t> const start(self.begin(), self.begin() + std::ptrdiff_t(std::min<std::size_t>(self.size(), 3000)));
        Mistreat(start, [](auto const& data) { ReadProgramDetails(data); });
    }
    CHECK(!ReadProgramDetails(std::vector<std::uint8_t> { 'h', 'e', 'l', 'l', 'o' }));
}

TEST(ReadsIconsFromPrograms)
{
    auto const data = SmallProgram();
    PE const program(data);
    CHECK(program.Resources().size() == 3);
    auto const images = ReadGroup(program, { 7, {} }, false);
    CHECK(images.size() == 1);
    auto const& icon = images.at(0);
    CHECK(icon.width == 2 && icon.height == 2 && icon.depth == 4);
    CHECK(icon.At(0, 0) == 0xffff0000);
    CHECK(icon.At(1, 0) == 0xff00ff00);
    CHECK(icon.At(0, 1) == 0xff0000ff);
    CHECK(icon.At(1, 1) == 0);
    CHECK(ReadGroup(program, { 8, {} }, false).empty());
    CHECK(ReadDib(*program.Find({ PE::Bitmap, {} }, { 0, "HI" })).At(0, 0) == 0xff112233);
}

TEST(ReadsBitmapsWithAGap)
{
    // One pixel, before which are bytes that nobody asked for, as in the pictures
    // of the users of Windows Vista
    Writer w;
    w.U8('B').U8('M').U32(0).U32(0).U32(14 + 40 + 6);
    w.U32(40).U32(1).U32(1).U16(1).U16(24).U32(0).U32(0).U32(0).U32(0).U32(0).U32(0);
    w.U8(9).U8(9).U8(9).U8(9).U8(9).U8(9);
    w.U8(0x33).U8(0x22).U8(0x11).U8(0);
    CHECK(ReadBmp(w.data).At(0, 0) == 0xff112233);
    Mistreat(w.data, [](auto const& data) { ReadBmp(data); });
}

TEST(ReadsCompressedBitmaps)
{
    // 4x2 in eight bits: a run, then single pixels.
    Writer w;
    w.U32(40).U32(4).U32(2).U16(1).U16(8).U32(1).U32(0).U32(0).U32(0).U32(3).U32(0);
    w.U32(0).U32(0xffffff).U32(0xff0000);
    w.U8(4).U8(1).U8(0).U8(0);
    w.U8(0).U8(3).U8(2).U8(1).U8(2).U8(0).U8(0).U8(1);
    auto const image = ReadDib(w.data);
    CHECK(image.At(3, 1) == 0xffffffff);
    CHECK(image.At(0, 0) == 0xffff0000);
    CHECK(image.At(1, 0) == 0xffffffff);
    CHECK(image.At(3, 0) == 0xff000000);
    Mistreat(w.data, [](auto const& data) { ReadDib(data); });
}

TEST(ReadsAnimatedCursors)
{
    auto const animation = ReadAni(SmallAnimation());
    CHECK(animation.frames.size() == 3);
    CHECK(animation.frames[0].milliseconds == 100);
    CHECK(animation.frames[1].milliseconds == 500);
    CHECK(animation.frames[2].images.at(0).hotX == 1);
    Mistreat(SmallAnimation(), [](auto const& data) { ReadAni(data); });
}

TEST(SurvivesBrokenPrograms)
{
    Mistreat(SmallProgram(), ReadEverything);
    CHECK(Throws([] { PE { Bytes() }; }));
    CHECK(Throws([] { Image(100000, 1); }));
}

TEST(ReadsFontsOfPixels)
{
    // Two letters, A and B, of 3x4 and 9x4 pixels.
    Writer font;
    font.U16(0x200).PadTo(66).U16(0).U16(8).PadTo(74).U16(3).U16(1).PadTo(88).U16(4).PadTo(95);
    font.data.push_back('A');
    font.data.push_back('B');
    std::uint16_t const bitmaps = 118 + 4 * 2;
    font.PadTo(118).U16(3).U16(bitmaps).U16(9).U16(bitmaps + 4);
    for (int const row : { 0x40, 0xa0, 0xe0, 0xa0, /* B, left */ 0xff, 0, 0, 0, /* and right */ 0x80, 0, 0, 0x80 })
        font.data.push_back(std::uint8_t(row));
    font.PadTo((font.data.size() + 15) / 16 * 16);
    Writer file;
    file.Text("MZ").PadTo(0x3c).U32(0x40).Text("NE").PadTo(0x40 + 0x24).U16(0x40);
    file.PadTo(0x80).U16(4).U16(0x8008).U16(1).U32(0).U16(0xb).U16(std::uint16_t(font.data.size() / 16)).U32(0).U32(0).U16(0);
    file.PadTo(0xb0).Add(font.data);

    auto const fonts = ReadFon(file.data);
    CHECK(fonts.size() == 1 && fonts.at(0).points == 8 && fonts.at(0).glyphs.size() == 2);
    auto const& a = fonts.at(0).glyphs.at(0);
    CHECK(a.width == 3 && (a.pixels == std::vector<bool> { 0, 1, 0, 1, 0, 1, 1, 1, 1, 1, 0, 1 }));
    auto const& b = fonts.at(0).glyphs.at(1);
    CHECK(b.width == 9 && b.pixels.at(8) && !b.pixels.at(9) && b.pixels.at(35));
    auto const bold = Emboldened(fonts.at(0));
    CHECK(bold.glyphs.at(0).width == 4 && (bold.glyphs.at(0).pixels == std::vector<bool> { 0, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 }));
    Mistreat(file.data, [](auto const& bad) { ReadFon(bad); });

    // Three characters from 0x84 on, of which the last is the default one, and the
    // middle one is missing.
    Writer gaps;
    gaps.U16(0x200).PadTo(66).U16(0).U16(8).PadTo(74).U16(1).U16(0).PadTo(88).U16(1).PadTo(95);
    for (int const byte : { 0x84, 0x86, 2 })
        gaps.data.push_back(std::uint8_t(byte));
    gaps.PadTo(118).U16(3).U16(130).U16(3).U16(131).U16(3).U16(131);
    for (int const row : { 0x40, 0xe0 })
        gaps.data.push_back(std::uint8_t(row));
    gaps.PadTo((gaps.data.size() + 15) / 16 * 16);
    Writer second;
    second.Text("MZ").PadTo(0x3c).U32(0x40).Text("NE").PadTo(0x40 + 0x24).U16(0x40);
    second.PadTo(0x80).U16(4).U16(0x8008).U16(1).U32(0).U16(0xb).U16(std::uint16_t(gaps.data.size() / 16)).U32(0).U32(0).U16(0);
    second.PadTo(0xb0).Add(gaps.data);
    auto const known = ReadFon(second.data);
    CHECK(known.at(0).glyphs.size() == 1 && known.at(0).glyphs.at(0).character == 0x84);
}

TEST(CursorsGetAShadow)
{
    Image image(8, 8);
    for (auto& pixel : image.pixels)
        pixel = 0xffffffff;
    image.hotX = 2;
    auto const shadowed = WithShadow(image);
    CHECK(shadowed.width == 20 && shadowed.hotX == 8 && shadowed.hotY == 6);
    CHECK(shadowed.At(8, 8) == 0xffffffff);            // the image itself
    CHECK(shadowed.At(0, 10) == 0);                    // nothing at the left
    CHECK((shadowed.At(15, 10) & 0xffffff) == 0 && shadowed.At(15, 10) >> 24 > 60); // dark at the right
}

TEST(ReadsSetupFiles)
{
    auto const text = std::string_view(
        "[AddReg]\r\n"
        "HKCU,\"Control Panel\\Colors\",\"ActiveTitle\",0x00000000,\"10 36 106\" ; blue\r\n"
        "HKCU,\"Schemes\",\"%name%\",0x00030001,\\\r\n    02,00,\\\r\n    ff\r\n"
        "HKCU,\"Odd\",\"a \"\"b\"\", c\",,\"x;y\"\r\n"
        "HKCU,%place%\\Sub,,,\"%SystemRoot%\\%name%.wav\"\r\n"
        "[SetupData]\r\nMajorVersion = 5\r\n"
        "[Strings]\r\nNAME=\"Red, White\"\r\nPLACE=\"Some\\Where\"\r\n");
    std::vector<std::uint8_t> const narrow(text.begin(), text.end());
    Writer wide;
    wide.U16(0xfeff).Wide(text, text.size());
    for (auto const& data : { narrow, wide.data }) {
        auto const inf = SetupInf::Parse(data);
        CHECK(inf.Text("control panel\\colors", "ACTIVETITLE") == "10 36 106");
        CHECK(inf.Entry("majorversion") == "5");
        CHECK(inf.Values().size() == 4);
        CHECK(inf.Values().at(1).name == "Red, White");
        CHECK((inf.Values().at(1).binary == std::vector<std::uint8_t> { 2, 0, 255 }));
        CHECK(inf.Text("Odd", "a \"b\", c") == "x;y");
        CHECK(inf.Text("Some\\Where\\Sub", "") == "%SystemRoot%\\Red, White.wav");
        Mistreat(data, [](auto const& bad) { SetupInf::Parse(bad); });
    }
}

TEST(ReadsSchemes)
{
    auto const scheme = ReadScheme("Mine", SmallScheme());
    CHECK(scheme.Get("Theme", "Name") == "Mine");
    CHECK(scheme.Get("Colors", "Scrollbar") == "#010203");
    CHECK(scheme.Get("Colors", "GradientInactiveTitle") == "#1d3a57");
    CHECK(scheme.GetInt("Metrics", "CaptionHeight") == 19);
    CHECK(scheme.GetInt("Metrics", "MenuHeight") == 20);
    CHECK(scheme.Get("Fonts", "Caption") == "Tahoma,-11,700,0");
    Mistreat(SmallScheme(), [](auto const& data) { ReadScheme("Bad", data); });
}

TEST(ImportsVisualStyles)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    auto const styles = directory.Path() / "Vitre32/Styles";
    auto const schemes = directory.Path() / "Vitre32/Schemes";
    auto const program = SmallStyle("[SysMetrics]\r\nBtnFace = 1 2 3 ; a comment\r\nCaptionBarHeight=30\r\nCaptionFont=Tahoma, 9, bold\r\n"
                                    "[Button.PushButton]\r\nImageFile=Blue\\Button.bmp\r\nBgType=ImageFile\r\nImageCount=1\r\nSizingMargins=1, 1, 0, 0\r\n[Missing]\r\nImageFile=None.bmp\r\n");
    auto const names = ImportVisualStyle(PE(program), "Own", styles, schemes);
    // Neither names nor files lead out of the directories.
    CHECK(names.size() == 1 && names[0].find('/') == std::string::npos);
    CHECK(std::filesystem::is_regular_file(schemes / (names[0] + ".ini")));

    ::setenv("XDG_DATA_HOME", directory.Path().c_str(), 1);
    auto const theme = Vitre::Theme::Load(schemes / (names[0] + ".ini"));
    CHECK(theme && (*theme)[Vitre::ColorRole::ButtonFace] == Vitre::Color::FromRgb(0x010203));
    CHECK((*theme)[Vitre::MetricRole::CaptionHeight] == 30 && (*theme)[Vitre::FontRole::Caption].bold && (*theme)[Vitre::FontRole::Caption].pixels == 12);
    auto const* skin = theme->GetSkin();
    CHECK(skin && skin->Has("button.pushbutton") && !skin->Has("missing") && !skin->Has("nothing"));
    // The green side grows, and the transparent one shows what is below.
    std::vector<std::uint32_t> pixels(4 * 2, 0xffffffff);
    Vitre::PixelCanvas canvas(pixels.data(), 4, 2, 4);
    CHECK(skin && skin->Draw(canvas, { 0, 0, 4, 2 }, "button.pushbutton"));
    CHECK(pixels[0] == 0xff008000 && pixels[3] == 0xffffffff);
    ::unsetenv("XDG_DATA_HOME");

    CHECK(Throws([&] { ImportVisualStyle(PE(SmallProgram()), "Own", styles, schemes); }));
    // Broken ones may fail, but not crash.
    std::mt19937 random(7);
    for (int i = 0; i < 300; ++i) {
        auto broken = program;
        for (int k = 0; k < 6; ++k)
            broken[0x200 + random() % (broken.size() - 0x200)] = std::uint8_t(random());
        try {
            ImportVisualStyle(PE(broken), "Own", styles, schemes);
        } catch (Error const&) {
        } catch (std::filesystem::filesystem_error const&) {
        }
    }
}

namespace {

std::vector<std::uint8_t> SmallPng(std::uint32_t color, int width = 2, int height = 1)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    Image image(width, height);
    std::fill(image.pixels.begin(), image.pixels.end(), color);
    WritePng(image, directory.Path() / "a.png");
    return ReadFile(directory.Path() / "a.png");
}

// One setting: numbers, or a resource instead of them
Writer& Setting(Writer& w, int property, int type, int ofClass, int part, int state, std::vector<int> const& numbers, int resource = 0)
{
    w.U32(std::uint32_t(property)).U32(std::uint32_t(type)).U32(std::uint32_t(ofClass)).U32(std::uint32_t(part)).U32(std::uint32_t(state));
    w.U32(std::uint32_t(resource)).U32(0).U32(resource ? 16 : std::uint32_t(4 * numbers.size()));
    for (int const number : numbers)
        w.U32(std::uint32_t(number));
    return w.PadTo((w.data.size() + 7) / 8 * 8);
}

// A visual style of Windows Vista, with a button and another one based on it
std::vector<std::uint8_t> SmallStyleOfVista()
{
    Writer classes;
    for (auto const* name : { "documentation", "globals", "sysmetrics", "Button", "Own::Button", "DWMWindow", "Bad]\n[x" })
        classes.Wide(name, std::string_view(name).size() + 1).PadTo((classes.data.size() + 7) / 8 * 8);
    // The first class is none, so the numbers of these begin after it.
    Writer bases;
    bases.U32(6);
    for (int const base : { -1, -1, -1, 2, -1, -1 })
        bases.U32(std::uint32_t(base));
    Writer w;
    Setting(w, 1616, 204, 2, 0, 0, { 0x030201 });    // btnface
    Setting(w, 1205, 207, 2, 0, 0, { 19 });          // captionbarheight
    Setting(w, 801, 210, 2, 0, 0, {}, 503);          // captionfont
    Setting(w, 4001, 200, 3, 1, 0, { 0 });           // bgtype: a picture
    Setting(w, 3001, 206, 3, 1, 0, {}, 12);          // imagefile
    Setting(w, 2401, 202, 3, 1, 0, { 2 });           // imagecount
    Setting(w, 3601, 205, 3, 1, 0, { 1, 2, 3, 4 });  // sizingmargins
    Setting(w, 3803, 204, 3, 1, 2, { 0x0000ff });    // textcolor while hot
    Setting(w, 3803, 204, 3, 1, 0, { 0x00ff00 });
    Setting(w, 3803, 204, 4, 0, 0, { 0xff0000 });    // of the class of the other
    Setting(w, 3803, 204, 4, 0, 3, { 0x808080 });    // of its state "3"
    Setting(w, 6000, 211, 3, 1, 0, { 5, 2, 0, 100, 200, 0 });
    Setting(w, 213, 213, 5, 0, 0, {}, 850);
    Setting(w, 8002, 209, 5, 57, 0, { 1, 2, 3, 4 }); // atlasrect
    Setting(w, 3001, 206, 5, 57, 0, {}, 99);         // a picture that is missing
    Setting(w, 9999, 202, 5, 57, 0, { 7 });
    Setting(w, 3803, 204, 6, 0, 0, { 0 });
    Writer texts; // of 496 to 511
    for (int i = 0; i < 16; ++i) {
        std::string const text = i == 7 ? "Segoe UI Bold, 9, Quality:ClearType" : "";
        texts.U16(unsigned(text.size())).Wide(text, text.size());
    }
    return Library({ { { 0, "CMAP" }, { 0, "CMAP" }, classes.data }, { { 0, "BCMAP" }, { 0, "BCMAP" }, bases.data }, { { 0, "VARIANT" }, { 0, "NORMAL" }, w.data },
        { { 0, "IMAGE" }, { 12, {} }, SmallPng(0xff008000, 2, 2) }, { { 0, "STREAM" }, { 850, {} }, SmallPng(0x80ffffff) }, { { PE::String, {} }, { 32, {} }, texts.data } });
}

// A file of the registry: AppEvents\\Schemes with two values, and a short one
std::vector<std::uint8_t> SmallHive()
{
    Writer w;
    w.Text("regf").PadTo(36).U32(32).PadTo(4096 + 32);
    auto const at = [&] { return std::uint32_t(w.data.size() - 4096); };
    auto const cell = [&](std::vector<std::uint8_t> const& data) {
        auto const place = at();
        w.U32(std::uint32_t(-std::int32_t(4 + (data.size() + 7) / 8 * 8 + 4)));
        w.Add(data).PadTo(4096 + place + 8 + (data.size() + 7) / 8 * 8);
        return place;
    };
    auto const key = [](std::string const& name, std::uint32_t children, std::uint32_t list, std::uint32_t values, std::uint32_t valueList) {
        return Writer().Text("nk").U16(0x20).PadTo(20).U32(children).U32(0).U32(list).U32(0).U32(values).U32(valueList).PadTo(72).U16(unsigned(name.size())).U16(0).Text(name).data;
    };
    // The root comes first, and is completed at the end.
    cell(key("Root", 1, 0, 0, 0));
    std::string const file = "%SystemRoot%\\media\\Ding.wav";
    auto const text = cell(Writer().Wide(file, file.size() + 1).data);
    auto const first = cell(Writer().Text("vk").U16(0).U32(std::uint32_t(2 * file.size() + 2)).U32(text).U32(2).U16(1).U16(0).data);
    auto const second = cell(Writer().Text("vk").U16(5).U32(0x80000004).U32(42).U32(4).U16(1).U16(0).Text("Speed").data);
    auto const values = cell(Writer().U32(first).U32(second).data);
    auto const schemes = cell(key("Schemes", 0, 0, 2, values));
    auto const deeper = cell(Writer().Text("lh").U16(1).U32(schemes).U32(0).data);
    auto const events = cell(key("AppEvents", 1, deeper, 0, 0));
    auto const leaf = cell(Writer().Text("li").U16(1).U32(events).data);
    auto const list = cell(Writer().Text("ri").U16(1).U32(leaf).data);
    w.Put32(4096 + 32 + 4 + 28, list);
    return w.data;
}

}

TEST(ImportsVisualStylesOfVista)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    auto const styles = directory.Path() / "Vitre32/Styles";
    auto const schemes = directory.Path() / "Vitre32/Schemes";
    auto const program = SmallStyleOfVista();
    PE const file(program);
    CHECK(file.Text(503) == "Segoe UI Bold, 9, Quality:ClearType" && file.Text(504).empty() && file.Text(5000).empty());
    StyleOptions options;
    options.basicName = "../Plain";
    auto const names = ImportVisualStyle(file, "Glass", styles, schemes, options);
    CHECK((names == std::vector<std::string> { "Glass", "-Plain" }));

    ::setenv("XDG_DATA_HOME", directory.Path().c_str(), 1);
    auto const theme = Vitre::Theme::Load(schemes / "Glass.ini");
    CHECK(theme && (*theme)[Vitre::ColorRole::ButtonFace] == Vitre::Color::FromRgb(0x010203));
    CHECK((*theme)[Vitre::MetricRole::CaptionHeight] == 19 && (*theme)[Vitre::FontRole::Caption].family == "Segoe UI");
    CHECK((*theme)[Vitre::FontRole::Caption].bold && (*theme)[Vitre::FontRole::Caption].pixels == 12);
    auto const* skin = theme->GetSkin();
    CHECK(skin);
    CHECK(skin->Get("button.pushbutton", "sizingmargins") == "1, 2, 3, 4");
    CHECK(skin->Get("button.pushbutton", "transitiondurations") == "5, 2, 0, 100, 200, 0");
    CHECK(skin->Get("button.pushbutton(hot)", "textcolor") == "255 0 0" && skin->Get("button.pushbutton(pressed)", "textcolor") == "0 255 0");
    CHECK(skin->Get("button.pushbutton(hot)", "imagecount") == "2");
    // A part of the class below counts before the class itself.
    CHECK(skin->Has("own::button.pushbutton") && skin->Get("own::button.pushbutton(hot)", "textcolor") == "255 0 0");
    CHECK(skin->Get("own::button.pushbutton", "textcolor") == "0 255 0");
    CHECK(skin->Get("own::button.other", "textcolor") == "0 0 255" && skin->Get("own::button.other(3)", "textcolor") == "128 128 128");
    CHECK(skin->Get("own::button", "textcolor") == "0 0 255" && skin->Get("button", "textcolor").empty());
    CHECK(skin->Get("dwmwindow", "diskstream") == "stream-850.png" && skin->Get("dwmwindow.topframe", "atlasrect") == "1, 2, 3, 4");
    CHECK(skin->Get("dwmwindow.topframe", "imagefile").empty() && skin->Get("dwmwindow.topframe", "property9999") == "7");
    auto const stream = ReadPng(ReadFile(styles / "glass-normalcolor/stream-850.png"));
    CHECK(stream.width == 2 && stream.pixels[0] == 0x80ffffff);
    // A name cannot make sections of its own.
    CHECK(skin->Get("x", "textcolor").empty());
    std::vector<std::uint32_t> pixels(4 * 2, 0xffffffff);
    Vitre::PixelCanvas canvas(pixels.data(), 4, 2, 4);
    CHECK(skin->Draw(canvas, { 0, 0, 4, 2 }, "own::button.pushbutton", 1) && pixels[0] == 0xff008000);
    CHECK(Vitre::ConfigFile::Load(schemes / "Glass.ini")->GetBool("Style", "Glass") == true);
    CHECK(Vitre::ConfigFile::Load(schemes / "-Plain.ini")->GetBool("Style", "Glass") == false);
    // Whoever is based on themselves
    auto style = *Vitre::ConfigFile::Load(styles / "glass-normalcolor/Style.ini");
    style.Set("button", "inherits", "own::button");
    std::filesystem::create_directories(styles / "circle");
    CHECK(style.Save(styles / "circle/Style.ini"));
    CHECK(Vitre::Skin::Load("circle")->Get("button.nothing", "nothing").empty());
    ::unsetenv("XDG_DATA_HOME");

    std::mt19937 random(11);
    for (int i = 0; i < 400; ++i) {
        auto broken = program;
        for (int k = 0; k < 6; ++k)
            broken[0x200 + random() % (broken.size() - 0x200)] = std::uint8_t(random() % 3 ? random() : 0xff);
        try {
            ImportVisualStyle(PE(broken), "Broken", styles, schemes);
        } catch (Error const&) {
        }
    }
}

TEST(ReadsTheRegistry)
{
    auto const hive = SmallHive();
    auto const all = ReadHive(hive, "");
    CHECK(all.Values().size() == 2);
    auto const some = ReadHive(hive, "appevents\\SCHEMES");
    CHECK(some.Text("AppEvents\\Schemes", "") == "%SystemRoot%\\media\\Ding.wav" && some.Text("AppEvents\\Schemes", "Speed") == "42");
    CHECK(ReadHive(hive, "AppEvents\\None").Values().empty());
    CHECK(Throws([&] { ReadHive(SmallProgram(), ""); }));
    Mistreat(hive, [](std::vector<std::uint8_t> const& data) { ReadHive(data, ""); });
    // A list that contains itself
    Writer circle { hive };
    for (std::size_t i = 4096; i + 8 < hive.size(); i += 4) {
        if (Bytes(hive).From(i).StartsWith("ri"))
            circle.Put32(i + 4, std::uint32_t(i - 4 - 4096));
    }
    CHECK(circle.data != hive && Throws([&] { ReadHive(circle.data, ""); }));
}

// The smallest Windows Vista there is, packed as the ISO is
// Windows has many files twice, as links to each other, also under the same name.
// The files of a disc that is mounted, whose names can be in any letters
TEST(ReadsDiscs)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    auto const root = directory.Path();
    for (auto const* place : { "disc/i386/lang", "disc/other/i386", "disc/sources" })
        std::filesystem::create_directories(root / place);
    for (auto const* file : { "disc/i386/txtsetup.sif", "disc/i386/SHELL32.DL_", "disc/i386/lang/deep.dl_", "disc/other/i386/shell32.dl_", "secret" })
        std::ofstream(root / file) << file;
    // A disc must not lead anywhere else.
    std::filesystem::create_symlink(root / "secret", root / "disc/i386/link.dl_");
    std::filesystem::create_symlink(root, root / "disc/i386/way");
    std::filesystem::permissions(root / "disc/i386/SHELL32.DL_", std::filesystem::perms::owner_read);
    auto const to = root / "out";
    SevenZip::Extract(root / "disc", { "I386/TXTSETUP.SIF", "I386/shell32.dl_", "I386/LINK.DL_", "I386/way/secret", "I386/none" }, to);
    auto const data = ReadFile(to / "SHELL32.DL_");
    CHECK(std::string(data.begin(), data.end()) == "disc/i386/SHELL32.DL_");
    CHECK(std::filesystem::exists(to / "txtsetup.sif"));
    CHECK(std::distance(std::filesystem::directory_iterator(to), {}) == 2);
    CHECK(Identify(root / "disc").empty());
}

TEST(UnpacksLinkedFiles)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    auto const root = directory.Path();
    for (auto const* place : { "wim/Windows/System32", "wim/Windows/winsxs/one", "wim/Windows/winsxs/two" })
        std::filesystem::create_directories(root / place);
    std::ofstream(root / "wim/Windows/System32/game.mui") << "game";
    std::filesystem::create_hard_link(root / "wim/Windows/System32/game.mui", root / "wim/Windows/winsxs/one/game.mui");
    std::filesystem::create_hard_link(root / "wim/Windows/System32/game.mui", root / "wim/Windows/winsxs/two/other.mui");
    std::ofstream(root / "wim/Windows/System32/last.dll") << "last";
    CHECK(std::system(("cd '" + (root / "wim").string() + "' && $(command -v 7z || command -v 7zz || command -v 7za) a -twim -snh '" + (root / "a.wim").string() + "' . > /dev/null").c_str()) == 0);
    auto const to = root / "out";
    SevenZip::Extract(root / "a.wim", { "Windows/System32/*", "Windows/winsxs/*/*.mui", "Windows/none.txt" }, to);
    for (auto const& [name, content] : { std::pair { "game.mui", "game" }, { "other.mui", "game" }, { "last.dll", "last" } }) {
        auto const data = ReadFile(to / name);
        CHECK(std::string(data.begin(), data.end()) == content);
    }
    CHECK(std::distance(std::filesystem::directory_iterator(to), {}) == 3);

    // 7-Zip itself says what is wrong.
    std::ofstream(root / "broken.wim") << "nothing of the kind";
    std::string reason;
    try {
        SevenZip::Extract(root / "broken.wim", { "a" }, to);
    } catch (Error const& error) {
        reason = error.what();
    }
    CHECK(reason.find("archive") != std::string::npos);
}

TEST(ImportsFromAnImage)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    auto const root = directory.Path();
    auto const write = [&](std::filesystem::path const& path, std::vector<std::uint8_t> const& data) {
        std::filesystem::create_directories((root / path).parent_path());
        std::ofstream(root / path, std::ios::binary).write(reinterpret_cast<char const*>(data.data()), std::streamsize(data.size()));
    };
    Writer version;
    version.PadTo(40).U32(0xfeef04bd).U32(0x10000).U32(0).U32(0).U32(6 << 16).PadTo(100);
    write("iso/sources/setup.exe", SmallProgram(&version.data));
    Writer icon;
    icon.U16(0).U16(1).U16(1).U8(0).U8(0).U8(0).U8(0).U16(1).U16(32).U32(1).U16(9);
    write("wim/Windows/System32/imageres.dll", Library({ { { PE::GroupIcon, {} }, { 3, {} }, icon.data }, { { PE::Icon, {} }, { 9, {} }, SmallPng(0x7f123456, 256, 256) } }));
    write("wim/Windows/System32/authui.dll", Library({ { { 0, "IMAGE" }, { 17000, {} }, SmallPng(0xff000000) }, { { 0, "IMAGE" }, { 17001, {} }, { 1, 2, 3 } } }));
    write("wim/Windows/Resources/Themes/Aero/aero.msstyles", SmallStyleOfVista());
    write("wim/Windows/Resources/Themes/aero.theme", Writer().Text("[VisualStyles]\r\nColorizationColor=0x45409efe\r\n").data);
    write("wim/Windows/Media/Windows Ding.wav", Writer().Text("RIFF").data);
    write("wim/Users/Default/NTUSER.DAT", SmallHive());
    write("wim/Windows/System32/config/DEFAULT", SmallHive());
    auto const pack = [&](std::string const& format, std::string const& from, std::string const& to) {
        return std::system(("cd '" + (root / from).string() + "' && { command -v 7z || command -v 7zz || command -v 7za; } > /dev/null && $(command -v 7z || command -v 7zz || command -v 7za) a " + format + " '" + (root / to).string() + "' . > /dev/null").c_str());
    };
    CHECK(pack("-twim", "wim", "iso/sources/install.wim") == 0);
    CHECK(pack("-tzip", "iso", "vista.iso") == 0);

    CHECK(Identify(root / "vista.iso") == "Vista" && IsSupported("Vista") && IsReady("Vista") && IsReady("7"));
    auto const result = ImportIso(root / "vista.iso", root / "out");
    CHECK(result.edition == "Vista" && result.directory == root / "out/Vista");
    auto const icons = result.directory / "Icons/Vitre32-Vista";
    auto const large = ReadPng(ReadFile(icons / "256x256/folder.png"));
    CHECK(large.width == 256 && large.pixels[0] == 0x7f123456);
    CHECK(!std::filesystem::exists(icons / "48x48/folder.png"));
    CHECK(std::filesystem::exists(result.directory / "Bitmaps/Orb1.png") && !std::filesystem::exists(result.directory / "Bitmaps/Orb2.png"));
    CHECK(std::filesystem::exists(result.directory / "Sounds/Windows Ding.wav"));
    auto const aero = Vitre::ConfigFile::Load(result.directory / "Schemes/Windows Aero.ini");
    CHECK(aero && aero->Get("Style", "GlassColor") == "#45409efe" && aero->Get("Colors", "ButtonFace") == "#010203");
    CHECK(std::filesystem::exists(result.directory / "Schemes/Windows Vista Basic.ini"));
    // Nothing of the large file stays, whether it works or not.
    CHECK(std::distance(std::filesystem::directory_iterator(root / "out"), {}) == 1);
    CHECK(pack("-tzip", "wim", "none.iso") == 0 && Identify(root / "none.iso").empty());
    CHECK(Throws([&] { ImportIso(root / "none.iso", root / "out"); }));
    CHECK(std::distance(std::filesystem::directory_iterator(root / "out"), {}) == 1);
}

TEST(PatchesIcons)
{
    // As a linker would write it
    Writer file { SmallProgram() };
    std::size_t const optional = 0x40 + 24;
    file.Put32(optional + 32, 0x1000);
    file.Put32(optional + 36, 0x200);
    file.Put32(optional + 56, 0x2000);
    file.Put32(optional + 60, 0x200);
    // Another one, whose icon has another color
    auto other = SmallProgram();
    auto const icon = SmallIcon();
    auto const at = std::search(other.begin(), other.end(), icon.begin(), icon.end());
    CHECK(at != other.end());
    at[44] = 0x12;
    PE const source((Bytes(other)));

    ResourcePatcher unchanged(file.data);
    unchanged.ReplaceIcon(99, source, 7); // there is none
    unchanged.ReplaceIcon(7, source, 99);
    CHECK(unchanged.Finish() == file.data);

    ResourcePatcher patcher(file.data);
    patcher.ReplaceIcon(7, source, 7);
    auto const result = patcher.Finish();
    PE const patched((Bytes(result)));
    CHECK(ReadGroup(patched, { 7, {} }, false).front().pixels == ReadGroup(source, { 7, {} }, false).front().pixels);
    CHECK(ReadGroup(patched, { 7, {} }, false).front().pixels != ReadGroup(PE(Bytes(file.data)), { 7, {} }, false).front().pixels);
    CHECK(patched.Resources().size() == 3); // the bitmap is still there
    CHECK(Bytes(result).U16(0x40 + 6) == 2 && Bytes(result).U32(optional + 56) == 0x3000);

    // Other resources instead of the old ones, in the only section that there is
    auto const swap = [](PE::Resource const& resource) -> std::optional<std::vector<std::uint8_t>> {
        return resource.type == PE::Name { PE::Bitmap, {} } ? std::optional(std::vector<std::uint8_t>(5000, 7)) : std::nullopt;
    };
    ResourcePatcher all(file.data);
    all.ReplaceAll(swap);
    auto const swapped = all.Finish();
    PE const replaced((Bytes(swapped)));
    CHECK(Bytes(swapped).U16(0x40 + 6) == 1 && replaced.Resources().size() == PE(Bytes(file.data)).Resources().size());
    CHECK(ReadGroup(replaced, { 7, {} }, false).front().pixels == ReadGroup(PE(Bytes(file.data)), { 7, {} }, false).front().pixels);
    for (auto const& resource : replaced.Resources())
        CHECK((resource.type == PE::Name { PE::Bitmap, {} }) == (resource.data.Size() == 5000));
    Mistreat(file.data, [&](Bytes bytes) {
        ResourcePatcher bad({ bytes.Data(), bytes.Data() + bytes.Size() });
        bad.ReplaceAll(swap);
        bad.Finish();
    });
    Mistreat(file.data, [&](Bytes bytes) {
        ResourcePatcher bad({ bytes.Data(), bytes.Data() + bytes.Size() });
        bad.ReplaceIcon(7, source, 7);
        bad.Finish();
    });
}

// The older format, which Wine can read, and texts that are put into a program
TEST(WritesOldStylesAndTexts)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    auto const root = directory.Path();
    std::ofstream(root / "Style.ini") << "[format]\nversion=2\n[sysmetrics]\ncaptionfont=Segoe UI, 9, Quality:ClearType\n"
                                         "[button]\nfont=Segoe UI, 9\n[button.pushbutton]\nimagefile=image-1.png\n[button.pushbutton(hot)]\ntextcolor=1 2 3\n"
                                         "[explorer::button]\ninherits=button\n[explorer::button.pushbutton(hot)]\ntextcolor=4 5 6\n[start::button]\nbgtype=none\n[dwmwindow]\nbgtype=none\n";
    Image image(2, 1);
    image.At(0, 0) = 0x80402000; // premultiplied
    image.At(1, 0) = 0xff102030;
    WritePng(image, root / "image-1.png");
    auto const style = MakeOldStyle(root);
    PE const made((Bytes(style)));
    CHECK(made.Find({ 0, "PACKTHEM_VERSION" }, { 1, {} })->U16(0) == 3);
    CHECK(made.Find({ 0, "SIZENAMES" }, { 1, {} }) && made.Find({ 0, "COLORNAMES" }, { 1, {} }) && made.Find({ 0, "FILERESNAMES" }, { 1, {} }));
    auto const text = *made.Find({ 0, "TEXTFILE" }, { 0, "NORMAL_INI" });
    std::string plain;
    for (std::size_t i = 0; i < text.Size(); i += 2)
        plain += char(text.U8(i));
    auto const has = [&](char const* what) { return plain.find(what) != std::string::npos; };
    CHECK(has("[sysmetrics]\r\ncaptionfont=Segoe UI, -12\r\n"));
    CHECK(has("[button.pushbutton]\r\nimagefile=IMAGE_1_PNG\r\n"));
    CHECK(has("[explorer::button.pushbutton]\r\nimagefile=IMAGE_1_PNG\r\n")); // as those can't inherit
    CHECK(has("[explorer::button.pushbutton(hot)]\r\ntextcolor=4 5 6\r\n"));
    CHECK(!has("start::") && !has("dwm") && !has("inherits") && !has("Quality"));
    auto const picture = ReadDib(*made.Find({ PE::Bitmap, {} }, { 0, "IMAGE_1_PNG" }));
    CHECK(picture.width == 2 && picture.At(0, 0) == 0x80804000 && picture.At(1, 0) == 0xff102030);
    CHECK(Throws([&] { MakeOldStyle(root / "nowhere"); }));

    // A block of texts, of which the second is "Hi"
    Writer strings;
    strings.U16(0).U16(2).U16('H').U16('i');
    for (int i = 2; i < 16; ++i)
        strings.U16(0);
    ResourceWriter writer;
    writer.Add({ PE::String, {} }, { 1, {} }, 1033, strings.data);
    writer.Add({ 0, "MUI" }, { 1, {} }, 1033, { 1 });
    // Any program will do, so it goes into the place of the other's resources.
    auto other = style;
    auto const section = writer.Finish(0x1000);
    std::copy(section.begin(), section.end(), other.begin() + 0x200);
    PE const texts((Bytes(other)));
    CHECK(texts.Text(1) == "Hi");
    ResourcePatcher patcher(style);
    patcher.AddTexts(texts);
    auto const result = patcher.Finish();
    PE const both((Bytes(result)));
    CHECK(both.Text(1).substr(0, 2) == "Hi" && both.Text(0).empty() && both.Text(2).empty());
    CHECK(both.Find({ PE::String, {} }, { 1, {} })->U16(2) == 3); // with its zero
    CHECK(both.Find({ PE::Bitmap, {} }, { 0, "IMAGE_1_PNG" }) && !both.Find({ 0, "MUI" }, { 1, {} }));
    Mistreat(other, [&](Bytes bytes) {
        PE const bad(bytes);
        ResourcePatcher another(style);
        another.AddTexts(bad);
        another.Finish();
    });
}

TEST(ReadsTextsOfPrograms)
{
    // The second text of a block
    Writer strings;
    strings.U16(0).U16(2).U16('H').U16('i');
    for (int i = 2; i < 16; ++i)
        strings.U16(0);
    // A menu bar with "A" and, within that, "B", and "C"
    Writer menu;
    menu.U16(0).U16(0);
    menu.U16(0x10).U16('A').U16(0);
    menu.U16(0x80).U16(7).U16('B').U16(0);
    menu.U16(0x80).U16(8).U16('C').U16(0);
    // A dialog "T" with a font and the button "OK"
    Writer dialog;
    dialog.U32(0x40).U32(0).U16(1).U16(0).U16(0).U16(9).U16(9).U16(0).U16(0).U16('T').U16(0).U16(8).U16('F').U16(0);
    while (dialog.data.size() % 4)
        dialog.U16(0);
    dialog.U32(0).U32(0).U16(1).U16(1).U16(9).U16(9).U16(1).U16(0xffff).U16(0x80).U16('O').U16('K').U16(0).U16(0);
    Writer messages;
    messages.U32(1).U32(5).U32(5).U32(16).U16(12).U16(1).U16('M').U16('\r').U16('\n').U16(0);
    ResourceWriter writer;
    writer.Add({ 4, {} }, { 20, {} }, 1041, menu.data);
    writer.Add({ 5, {} }, { 30, {} }, 1041, dialog.data);
    writer.Add({ PE::String, {} }, { 2, {} }, 1041, strings.data);
    writer.Add({ 11, {} }, { 1, {} }, 1041, messages.data);
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    std::ofstream(directory.Path() / "Style.ini") << "[format]\nversion=2\n[sysmetrics]\ncaptionfont=Segoe UI, 9\n";
    auto file = MakeOldStyle(directory.Path());
    auto const section = writer.Finish(0x1000);
    file.resize(std::max(file.size(), section.size() + 0x200));
    std::copy(section.begin(), section.end(), file.begin() + 0x200);
    PE const program((Bytes(file)));
    auto const texts = ReadTexts(program);
    auto const is = [&](char const* place, char const* text) { return texts.contains(place) && texts.at(place) == text; };
    CHECK(is("S17", "Hi") && is("M20.1", "A") && is("M20.1.1", "B") && is("M20.2", "C") && is("D30.0", "T") && is("D30.1", "OK") && is("G5", "M"));
    CHECK(texts.size() == 7);
    CHECK(program.Language() == 1041);
    Mistreat(file, [](Bytes bytes) { ReadTexts(PE(bytes)); });
}

TEST(FitsTranslations)
{
    CHECK(ToOurForm("%s of %d (%1!s!)\tCtrl+C") == "%1 of %2 (%1)" && ToOurForm("100%% %.2f") == "100% %1");
    CHECK(WithoutMnemonic("開く(&O)...") == "開く..." && WithoutMnemonic("A && &B") == "A & B");
    CHECK(Fitted("Open", "開く(&O)...") == "開く");
    CHECK(Fitted("&Open...", "開く(&O)") == "開く(&O)...");
    CHECK(Fitted("&View", "表示") == "表示(&V)" && Fitted("&View", "Ansicht") == "Ansicht");
    CHECK(Fitted("&Datei", "Datei") == "&Datei");
    CHECK(Fitted("Name:", "名前(&N):") == "名前:" && Fitted("Name", "名前:") == "名前");
    CHECK(Fitted("%1 of %2", "%2!d! 個中 %1!d! 個") == "%2 個中 %1 個");
    CHECK(Fitted("%1 files", "ファイル").empty()); // what belongs there would be lost
    CHECK(Fitted(" and ", " と") == " と " && Fitted("See this", "<a href=\"x\">これ</a>") == "これ");
    CHECK(Fitted("One line", "一\r\n行") == "一行" && Fitted("One line", "eine\nZeile") == "eine Zeile");
}

TEST(ReadsShortcuts)
{
    std::vector<std::uint8_t> data;
    auto const u16 = [&](unsigned v) { data.push_back(std::uint8_t(v)); data.push_back(std::uint8_t(v >> 8)); };
    auto const u32 = [&](std::uint32_t v) { u16(v & 0xffff); u16(v >> 16); };
    auto const text = [&](std::string_view t) {
        u16(unsigned(t.size()));
        for (char const c : t)
            u16(std::uint8_t(c));
    };
    u32(0x4c);
    u32(0x00021401);
    data.resize(0x14);
    u32(1 | 2 | 4 | 0x40 | 0x80); // ids, link info, description, icon, Unicode
    data.resize(0x4c);
    u16(3);
    data.resize(data.size() + 3);
    std::string const path = "C:\\Program Files\\Test\\test.exe";
    auto const info = data.size();
    for (auto const v : { std::uint32_t(0x1c + path.size() + 1), 0x1cu, 1u, 0u, 0x1cu, 0u, std::uint32_t(0x1c + path.size()) })
        u32(v);
    data.insert(data.end(), path.begin(), path.end());
    data.push_back(0);
    CHECK(data.size() - info == 0x1c + path.size() + 1);
    text("What it does");
    text("C:\\icon.ico");

    auto const shortcut = ReadShortcut(data);
    CHECK(shortcut.target == path);
    CHECK(shortcut.description == "What it does");
    CHECK(shortcut.icon == "C:\\icon.ico");
    // Shorter or changed ones may be refused, but nothing worse.
    for (std::size_t size = 0; size < data.size(); ++size) {
        try {
            ReadShortcut(std::vector(data.begin(), data.begin() + std::ptrdiff_t(size)));
            CHECK(false);
        } catch (Error const&) {
        }
        for (auto const value : { 0x00, 0x7f, 0xff }) {
            auto changed = data;
            changed[size] = std::uint8_t(value);
            try {
                ReadShortcut(changed);
            } catch (Error const&) {
            }
        }
    }
}

TEST(GivesFontsTheWidthsOfWindows)
{
    // Numbers in fonts have the highest byte first.
    auto const big = [](Writer& w, int v) -> Writer& { return w.U8(unsigned(v) >> 8 & 255).U8(unsigned(v) & 255); };
    std::map<std::string, Writer> tables;
    auto& head = tables["head"];
    for (int i = 0; i < 27; ++i)
        big(head, i == 9 ? 2048 : 0);
    big(big(big(tables["maxp"], 1), 0), 3);
    for (int i = 0; i < 18; ++i)
        big(tables["hhea"], i == 17 ? 3 : 0);
    // Widths and what is left of the letters: the first is too narrow at 12 pixels.
    for (int const v : { 1073, 100, 1024, 100, 1200, 0 })
        big(tables["hmtx"], v);
    big(big(big(big(tables["hdmx"], 0), 1), 0), 8).U8(12).U8(7).U8(7).U8(6).U8(7).U8(0).U8(0).U8(0);
    Writer font;
    big(big(big(big(big(big(font, 1), 0), int(tables.size())), 0), 0), 0);
    int offset = 12 + 16 * int(tables.size());
    int widths = 0;
    for (auto const& [name, table] : tables) {
        if (name == "hmtx")
            widths = offset;
        big(big(big(big(big(big(font.Text(name), 0), 0), 0), offset), 0), int(table.data.size()));
        offset += int(table.data.size());
    }
    for (auto const& [name, table] : tables)
        font.Add(table.data);

    auto const result = WithDeviceWidths(font.data);
    auto const at = [&](int i) { return result[std::size_t(widths + 2 * i)] << 8 | result[std::size_t(widths + 2 * i + 1)]; };
    CHECK(result.size() == font.data.size());
    CHECK((at(0) * 12 + 1024) / 2048 == 7 && at(0) < 1120 && at(1) == 100 + (at(0) - 1073) / 2);
    CHECK(at(2) == 1024 && at(3) == 100 && at(4) == 1200); // which were right
    // Damaged ones
    for (std::size_t size = 0; size < font.data.size(); ++size) {
        auto part = font.data;
        part.resize(size);
        try {
            WithDeviceWidths(part);
        } catch (Error const&) {
        }
    }
    auto random = std::mt19937(5);
    for (int i = 0; i < 2000; ++i) {
        auto other = font.data;
        for (int j = 0; j < 4; ++j)
            other[random() % other.size()] = std::uint8_t(random());
        try {
            WithDeviceWidths(other);
        } catch (Error const&) {
        }
    }
}

TEST(WritesImagesAndCursors)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    auto const icon = ReadIco(SmallCursorFile()).at(0);
    WritePng(icon, directory.Path() / "a.png");
    auto const again = ReadPng(ReadFile(directory.Path() / "a.png"));
    CHECK(again.pixels == icon.pixels);
    Mistreat(ReadFile(directory.Path() / "a.png"), [](auto const& data) { ReadPng(data); });

    WriteXcursor(ReadAni(SmallAnimation()), directory.Path() / "cursor");
    auto const cursor = ReadFile(directory.Path() / "cursor");
    Bytes const bytes(cursor);
    CHECK(bytes.StartsWith("Xcur"));
    CHECK(bytes.U32(12) == 6); // three frames in two sizes
    CHECK(bytes.U32(16 + 4) == 24);
    auto const first = bytes.From(bytes.U32(16 + 8));
    CHECK(first.U32(16) == 2 && first.U32(24) == 1 && first.U32(32) == 100);
    CHECK(first.U32(36) == 0xffff0000);
}

TEST(RefusesLinksAndOtherFiles)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    std::filesystem::create_symlink("/etc/passwd", directory.Path() / "link");
    CHECK(Throws([&] { ReadFile(directory.Path() / "link"); }));
    CHECK(Throws([&] { ReadFile(directory.Path()); }));
    std::ofstream(directory.Path() / "not.iso") << "nonsense";
    CHECK(Throws([&] { ImportIso(directory.Path() / "not.iso", directory.Path() / "out"); }));
    CHECK(Throws([&] { ImportIso(directory.Path() / "missing.iso", directory.Path() / "out"); }));
    // Nothing is left behind.
    CHECK(std::filesystem::is_empty(directory.Path() / "out"));
}

TEST(SharesAnImport)
{
    namespace fs = std::filesystem;
    TemporaryDirectory const directory(fs::temp_directory_path());
    auto const import = directory.Path() / "Mine/2000";
    auto const target = directory.Path() / "All/Windows";
    fs::create_directories(import / "Icons");
    std::ofstream(import / "Manifest.ini") << "[Import]\nEdition=2000\nFormat=5\nIso=/home/someone/secret.iso\n";
    std::ofstream(import / "Icons/a.png") << "picture";
    fs::permissions(import / "Icons/a.png", fs::perms(0600));
    fs::create_symlink("a.png", import / "Icons/b.png");
    auto const read = [](fs::path const& path) {
        std::ifstream file(path);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };

    CHECK(Share(import, target) == target / "2000");
    CHECK(read(target / "2000/Icons/b.png") == "picture");
    CHECK(fs::is_symlink(target / "2000/Icons/b.png"));
    CHECK(fs::status(target / "2000").permissions() == fs::perms(0755));
    CHECK(fs::status(target / "2000/Icons/a.png").permissions() == fs::perms(0644));
    CHECK(fs::status(target / "2000/Manifest.ini").permissions() == fs::perms(0644));
    CHECK(read(target / "2000/Manifest.ini").find("secret") == std::string::npos);

    // A second one replaces the first, without what is gone.
    fs::remove(import / "Icons/b.png");
    Share(import, target);
    CHECK(!fs::exists(target / "2000/Icons/b.png"));

    // Nothing may lead root elsewhere. The last good copy stays.
    for (auto const* place : { "/etc/passwd", "../../../secret", "..", "Icons/a.png" }) {
        fs::create_symlink(place, import / "Icons/c.png");
        CHECK(Throws([&] { Share(import, target); }));
        fs::remove(import / "Icons/c.png");
    }
    CHECK(::mkfifo((import / "pipe").c_str(), 0600) == 0);
    CHECK(Throws([&] { Share(import, target); }));
    CHECK(read(target / "2000/Icons/a.png") == "picture");
    CHECK(std::distance(fs::directory_iterator(target), {}) == 1);

    std::ofstream(import / "Manifest.ini") << "[Import]\nEdition=../../etc\n";
    CHECK(Throws([&] { Share(import, target); }));
    CHECK(Throws([&] { Share(directory.Path(), target); }));
}

TEST(SharesOnlyNewerImports)
{
    namespace fs = std::filesystem;
    TemporaryDirectory const directory(fs::temp_directory_path());
    auto const imports = directory.Path() / "Mine";
    auto const target = directory.Path() / "All/Windows";
    auto const make = [&](std::string const& edition, int format, std::string const& content) {
        fs::create_directories(imports / edition);
        std::ofstream(imports / edition / "Manifest.ini") << "[Import]\nEdition=" << edition << "\nFormat=" << format << "\n";
        std::ofstream(imports / edition / "a.png") << content;
    };
    auto const shared = [&](std::string const& edition) {
        std::ifstream file(target / edition / "a.png");
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    make("7", 20, "old");
    make("XP", 20, "old");
    CHECK(ShareNewer(imports, target) == 0); // only what is shared already is renewed
    CHECK(!fs::exists(target / "7"));
    Share(imports / "7", target);
    CHECK(!IsNewer(imports / "7", target / "7"));
    CHECK(ShareNewer(imports, target) == 0);
    make("7", 27, "new");
    CHECK(IsNewer(imports / "7", target / "7"));
    CHECK(ShareNewer(imports, target) == 1);
    CHECK(shared("7") == "new" && !fs::exists(target / "XP"));
    // An older one never replaces it.
    make("7", 21, "old");
    CHECK(ShareNewer(imports, target) == 0 && shared("7") == "new");
}

TEST(SharesOnlyLayouts)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    auto const mine = directory.Path() / "Settings.ini";
    auto const target = directory.Path() / "Login/Vitre32/Settings.ini";
    std::ofstream(mine) << "[Theme]\nScheme=Rose\n[Run]\nCommand1=secret\n[Keyboard]\nLayout=de\nRepeatRate=5\n"
                           "[Display]\nMain=DP-2\n[Monitor DP-2]\nMode=1920x1080@60000\nPosition=0,0\n";
    ShareSettings(mine, target);
    CHECK(std::filesystem::status(target).permissions() == std::filesystem::perms(0644));
    auto const shared = Vitre::ConfigFile::Load(target).value();
    CHECK(shared.Get("Keyboard", "Layout") == "de" && shared.Get("Display", "Main") == "DP-2");
    CHECK(shared.Get("Monitor DP-2", "Mode") == "1920x1080@60000" && shared.Get("Monitor DP-2", "Position") == "0,0");
    CHECK(!shared.Get("Theme", "Scheme") && !shared.Get("Run", "Command1") && !shared.Get("Keyboard", "RepeatRate"));
    // The version of Windows only counts with its artwork.
    std::ofstream(mine) << "[Shell]\nEdition=XP\nWelcomeScreen=false\n";
    ShareSettings(mine, target);
    CHECK(!Vitre::ConfigFile::Load(target).value().Get("Shell", "Edition"));
    std::filesystem::create_directories(directory.Path() / "Windows/XP");
    ShareSettings(mine, target);
    CHECK(Vitre::ConfigFile::Load(target).value().Get("Shell", "Edition") == "XP" && Vitre::ConfigFile::Load(target).value().GetBool("Shell", "WelcomeScreen") == false);
    // Someone without settings gets the defaults back.
    ShareSettings(directory.Path() / "none.ini", target);
    CHECK(Vitre::ConfigFile::Load(target).value().Sections().empty());
}

TEST(KeepsTheSettingsOfTheLoginScreen)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    auto const mine = directory.Path() / "Mine.ini";
    auto const target = directory.Path() / "Login/Vitre32/Settings.ini";
    auto const picture = directory.Path() / "Picture.jpg";
    auto const get = [&](char const* section, char const* key) { return Vitre::ConfigFile::Load(target).value().Get(section, key); };
    for (auto const* edition : { "Vista", "7" })
        std::filesystem::create_directories(directory.Path() / "Windows" / edition);
    std::ofstream(picture) << "a picture";
    std::ofstream(mine) << "[Shell]\nEdition=Vista\n[Login]\nEdition=7\nShowOrb=true\nBackground=/etc/passwd\n";
    ShareSettings(mine, target, {}, picture);
    CHECK(get("Shell", "Edition") == "7" && get("Login", "ShowOrb") == "true");
    // Only the copy of the picture, whatever the settings say
    auto const copy = target.parent_path() / "Background";
    CHECK(get("Login", "Background") == copy.string() && std::filesystem::file_size(copy) == 9);
    CHECK(std::filesystem::status(copy).permissions() == std::filesystem::perms(0644));
    // Other programs know nothing of that, and leave it.
    std::ofstream(mine) << "[Shell]\nEdition=Vista\n";
    ShareSettings(mine, target);
    CHECK(get("Shell", "Edition") == "7" && get("Login", "ShowOrb") == "true" && get("Login", "Background") == copy.string());
    // A link could lead to a file that only root may read.
    std::filesystem::create_symlink("/etc/passwd", directory.Path() / "Link.jpg");
    bool isRefused = false;
    try {
        ShareSettings(mine, target, {}, directory.Path() / "Link.jpg");
    } catch (Error const&) {
        isRefused = true;
    }
    CHECK(isRefused);
    std::ofstream(mine) << "[Login]\nEdition=Vista\nShowOrb=false\nBackground=\n";
    ShareSettings(mine, target);
    CHECK(get("Shell", "Edition") == "Vista" && get("Login", "ShowOrb") == "false" && !get("Login", "Background") && !std::filesystem::exists(copy));
}

TEST(PutsAPreparedImportIntoPlace)
{
    TemporaryDirectory const directory(std::filesystem::temp_directory_path());
    auto const before = std::string(std::getenv("XDG_DATA_HOME") ? std::getenv("XDG_DATA_HOME") : "");
    ::setenv("XDG_DATA_HOME", directory.Path().c_str(), 1);
    auto const write = [&](char const* where, char const* format, char const* text) {
        auto const to = directory.Path() / "Vitre32" / where / "XP";
        std::filesystem::create_directories(to);
        std::ofstream(to / "Manifest.ini") << "[Import]\nEdition=XP\nFormat=" << format << "\n";
        std::ofstream(to / text) << text;
    };
    CHECK(!UsePrepared());
    write("Windows", "2", "old");
    // One that gives no more is of no use.
    write("NextImport", "2", "strange");
    CHECK(!UsePrepared() && std::filesystem::exists(directory.Path() / "Vitre32/Windows/XP/old"));
    CHECK(!std::filesystem::exists(directory.Path() / "Vitre32/NextImport"));
    write("NextImport", "3", "better");
    CHECK(UsePrepared() && std::filesystem::exists(directory.Path() / "Vitre32/Windows/XP/better"));
    write("Windows", "2", "old");
    write("NextImport", FormatVersion(), "new");
    CHECK(UsePrepared() && std::filesystem::exists(directory.Path() / "Vitre32/Windows/XP/new") && !std::filesystem::exists(directory.Path() / "Vitre32/Windows/XP/old"));
    CHECK(!UsePrepared());
    before.empty() ? ::unsetenv("XDG_DATA_HOME") : ::setenv("XDG_DATA_HOME", before.c_str(), 1);
}

namespace {

// Broken files may be refused, but nothing else may happen.
template<typename Read>
void Break(std::vector<std::uint8_t> const& good, Read read)
{
    for (std::size_t size = 0; size < good.size(); size += 1 + size / 40) {
        try {
            read(std::vector<std::uint8_t>(good.begin(), good.begin() + std::ptrdiff_t(size)));
        } catch (Error const&) {
        }
    }
    std::mt19937 random(7);
    for (int i = 0; i < 4000; ++i) {
        auto broken = good;
        for (int k = 0; k < 1 + i % 4; ++k)
            broken[random() % broken.size()] = std::uint8_t(random() % 3 == 0 ? 0xff : random());
        try {
            read(broken);
        } catch (Error const&) {
        }
    }
}

std::vector<std::uint8_t> MadeUpTexture()
{
    Writer file;
    file.U32(0xa0a1a2a3).U32(4).U32(3).U32(8).U32(1).U32(0);
    for (unsigned i = 0; i < 256; ++i)
        file.U32(i == 9 ? 0x00ff00ff : 0xff000000 | i * 0x010203);
    // The lowest row first: four of a color, then two and a jump, then as they are
    file.U8(4).U8(1);
    file.U8(2).U8(2).U8(0).U8(2).U8(1).U8(0).U8(1).U8(9);
    file.U8(0).U8(6).U8(3).U8(4).U8(5).U8(6).U8(0).U8(1);
    return file.data;
}

std::vector<std::uint8_t> MadeUpCharacter()
{
    auto const text = [](Writer& file, std::string_view words) {
        file.U32(std::uint32_t(words.size()));
        if (!words.empty())
            file.Wide(words, words.size() + 1);
    };
    Writer file;
    file.U32(0xabcdabc3).PadTo(36);
    auto const place = [&](std::size_t entry, std::size_t from) {
        file.Put32(entry, std::uint32_t(from));
        file.Put32(entry + 4, std::uint32_t(file.data.size() - from));
    };
    auto const info = file.data.size();
    file.U32(0x20001).U32(0).U32(0).PadTo(info + 28).U16(4).U16(2).U8(0).U32(0).U32(0);
    file.U32(3).U32(0x000000).U32(0x0000ff).U32(0x00ff00);
    place(4, info);
    auto const names = file.data.size();
    file.U16(1).U16(0x409);
    text(file, "Rex");
    text(file, "A dog");
    text(file, "");
    place(info + 4, names);
    // Two pictures, of which the second is packed
    std::array<std::size_t, 2> pictures {};
    std::array<std::size_t, 2> ends {};
    pictures[0] = file.data.size();
    file.U8(0).U16(4).U16(2).U8(0).U32(8).U8(1).U8(1).U8(1).U8(1).U8(0).U8(0).U8(1).U8(1).U32(0).U32(0);
    ends[0] = file.data.size();
    pictures[1] = file.data.size();
    // Nine bits for each of four points that are there as they are
    std::vector<std::uint8_t> packed { 0 };
    std::uint64_t bits = 0;
    for (int i = 0; i < 4; ++i)
        bits |= std::uint64_t(2) << (i * 9 + 1);
    for (int i = 0; i < 6; ++i)
        packed.push_back(std::uint8_t(bits >> 8 * i));
    file.U8(0).U16(2).U16(1).U8(1).U32(std::uint32_t(packed.size())).Add(packed).U32(0).U32(0);
    ends[1] = file.data.size();
    auto const list = file.data.size();
    file.U32(2);
    for (std::size_t i = 0; i < 2; ++i)
        file.U32(std::uint32_t(pictures[i])).U32(std::uint32_t(ends[i] - pictures[i])).U32(0);
    place(20, list);
    auto const sound = file.data.size();
    file.Text("RIFF");
    auto const sounds = file.data.size();
    file.U32(1).U32(std::uint32_t(sound)).U32(4).U32(0);
    place(28, sounds);
    auto const motion = file.data.size();
    text(file, "Greet");
    file.U8(2);
    text(file, "");
    file.U16(2);
    file.U16(2).U32(1).U16(1).U16(0).U32(0).U16(0).U16(0); // the packed one in front
    file.U16(0).U16(10).U16(0xffff).U8(1).U16(1).U16(50).U8(0);
    file.U16(0).U16(0xffff).U16(5).U16(0xffff).U8(0).U8(0);
    auto const motionEnd = file.data.size();
    auto const motions = file.data.size();
    file.U32(1);
    text(file, "GREET");
    file.U32(std::uint32_t(motion)).U32(std::uint32_t(motionEnd - motion));
    place(12, motions);
    return file.data;
}

}

TEST(ReadsTexturesOfTheMaze)
{
    auto const file = MadeUpTexture();
    auto const texture = ReadPackedTexture(file);
    CHECK(texture.picture.width == 4 && texture.picture.height == 3);
    CHECK((texture.places.At(0, 2) & 255) == 1 && (texture.places.At(3, 2) & 255) == 1);
    CHECK((texture.places.At(1, 1) & 255) == 2 && (texture.places.At(2, 1) & 255) == 0 && (texture.places.At(3, 1) & 255) == 9);
    CHECK((texture.places.At(0, 0) & 255) == 3 && (texture.places.At(3, 0) & 255) == 6);
    CHECK(texture.picture.At(0, 0) == (0xff000000 | 3 * 0x010203) && texture.picture.At(3, 1) == 0x00ff00ff);
    CHECK(texture.colors.width == 256 && texture.colors.At(2, 0) == 0xff020406);
    Break(file, [](std::vector<std::uint8_t> const& broken) { (void)ReadPackedTexture(broken); });
}

TEST(ReadsFigures)
{
    auto const file = MadeUpCharacter();
    try {
        auto const dog = ReadCharacter(file);
        CHECK(dog.name == "Rex" && dog.description == "A dog");
        CHECK(dog.width == 4 && dog.height == 2 && dog.sounds.size() == 1 && dog.images.size() == 1);
        CHECK(dog.motions.size() == 1 && dog.motions[0].name == "Greet" && dog.motions[0].frames.size() == 2);
        auto const& first = dog.motions[0].frames[0];
        CHECK(first.image == 0 && first.sound == 0 && first.milliseconds == 100 && first.exit == -1);
        CHECK(first.branches.size() == 1 && first.branches[0].frame == 1 && first.branches[0].percent == 50);
        CHECK(dog.motions[0].frames[1].image == -1 && dog.motions[0].frames[1].sound == -1);
        // From the bottom up: the upper row has two points at the right, with the other
        // picture over the third
        auto const& image = dog.images[0];
        CHECK((image.At(0, 0) >> 24) == 0 && (image.At(3, 0) >> 24) == 255 && (image.At(0, 1) >> 24) == 255);
        CHECK(image.At(1, 0) != image.At(3, 0) && (image.At(1, 0) >> 24) == 255);
    } catch (Error const& error) {
        std::cerr << error.what() << '\n';
        CHECK(false);
    }
    Break(file, [](std::vector<std::uint8_t> const& broken) { (void)ReadCharacter(broken); });
}
