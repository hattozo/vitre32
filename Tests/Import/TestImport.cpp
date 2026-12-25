// SPDX-License-Identifier: BSD-2-Clause
#include "TestHarness.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreImport/BitmapFont.h>
#include <LibVitreImport/Image.h>
#include <LibVitreImport/Importer.h>
#include <LibVitreImport/ProgramDetails.h>
#include <LibVitreImport/ResourcePatcher.h>
#include <LibVitreImport/Scheme.h>
#include <LibVitreImport/SevenZip.h>
#include <LibVitreImport/Share.h>
#include <LibVitreImport/Shortcut.h>
#include <LibVitreImport/VisualStyle.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreTheme/Theme.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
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
    Mistreat(file.data, [&](Bytes bytes) {
        ResourcePatcher bad({ bytes.Data(), bytes.Data() + bytes.Size() });
        bad.ReplaceIcon(7, source, 7);
        bad.Finish();
    });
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
