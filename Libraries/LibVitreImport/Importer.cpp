// SPDX-License-Identifier: BSD-2-Clause
#include "Importer.h"

#include "BitmapFont.h"
#include "Image.h"
#include "Scheme.h"
#include "SevenZip.h"
#include "VisualStyle.h"

#include <LibVitreCore/XdgPaths.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>

namespace Vitre::Import {

namespace fs = std::filesystem;

// Raise it when an earlier import lacks something that programs rely on.
static constexpr char const* FormatVersion = "10"; // raise it when an import gives more than before

static std::optional<fs::path> FindIn(fs::path const& directory, std::string_view name)
{
    std::error_code ec;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        if (EqualsIgnoringCase(it->path().filename().string(), name))
            return it->path();
    }
    return {};
}

// The version in the resources of a program, such as 6.1.
static std::pair<int, int> VersionOf(Bytes data)
{
    PortableExecutable const program(data);
    for (auto const& resource : program.Resources()) {
        if (resource.type.id != 16)
            continue;
        // VS_FIXEDFILEINFO begins with this, after a name of 32 bytes.
        for (std::size_t at = 0; at + 24 <= resource.data.Size(); at += 4) {
            if (resource.data.U32(at) == 0xfeef04bd)
                return { resource.data.U16(at + 18), resource.data.U16(at + 16) };
        }
    }
    return {};
}

static std::string EditionOf(fs::path const& iso, fs::path const& directory)
{
    // One for the versions up to XP, the other for those since Vista.
    SevenZip::Extract(iso, { "I386/TXTSETUP.SIF", "sources/setup.exe" }, directory);
    if (auto const file = FindIn(directory, "txtsetup.sif")) {
        auto const setup = SetupInf::Parse(ReadFile(*file));
        auto const version = setup.Entry("MajorVersion").value_or("") + "." + setup.Entry("MinorVersion").value_or("");
        return version == "5.0" ? "2000" : version == "5.1" ? "XP" : "";
    }
    if (auto const file = FindIn(directory, "setup.exe")) {
        auto const data = ReadFile(*file);
        auto const version = VersionOf(data);
        return version == std::pair(6, 0) ? "Vista" : version == std::pair(6, 1) ? "7" : "";
    }
    return {};
}

bool IsSupported(std::string_view edition) { return edition == "2000" || edition == "XP"; }

std::string Identify(fs::path const& iso)
{
    try {
        TemporaryDirectory const directory(fs::temp_directory_path());
        return EditionOf(iso, directory.Path());
    } catch (std::exception const&) {
        return {};
    }
}

namespace {

class Importer {
public:
    Importer(fs::path iso, fs::path const& target, std::function<void(std::string const&, int)> progress)
        : m_iso(std::move(iso))
        , m_target(target)
        , m_progress(std::move(progress))
        , m_work(target)
        , m_out(m_work.Path() / "Result")
    {
    }

    Result Run()
    {
        FindEdition();
        Unpack();
        Report("Converting icons", 40);
        Icons();
        Report("Converting cursors", 65);
        Cursors();
        Report("Copying sounds, fonts and wallpapers", 75);
        Files("Sounds");
        Files("Fonts");
        PixelFonts();
        Files("Wine");
        Wallpapers();
        Bitmaps();
        Report("Reading color schemes", 90);
        Schemes();
        ForEach("VisualStyles", [&](Item const& item) { ImportVisualStyle(Open(item.file), item.names[0], m_out / "Styles", m_out / "Schemes"); });
        SoundSchemes();
        Finish();
        Report("Done", 100);
        return std::move(m_result);
    }

private:
    struct Program {
        std::vector<std::uint8_t> data;
        std::unique_ptr<PortableExecutable> resources;
    };

    void Report(std::string const& what, int percent) const
    {
        if (m_progress)
            m_progress(what, percent);
    }
    void Problem(std::string text) { m_result.problems.push_back(std::move(text)); }

    void FindEdition()
    {
        Report("Looking at the ISO", 0);
        if (!fs::is_regular_file(m_iso))
            throw Error(m_iso.string() + " is not a file");
        m_result.edition = EditionOf(m_iso, m_work.Path() / "Version");
        if (m_result.edition.empty())
            throw Error("this is no ISO of a known version of Windows");
        if (!IsSupported(m_result.edition))
            throw Error("this is Windows " + m_result.edition + ", which is not supported yet");

        auto const table = XdgPaths::FindResource("Import/" + m_result.edition + ".ini");
        if (auto config = table ? ConfigFile::Load(*table) : std::nullopt)
            m_table = std::move(*config);
        else
            throw Error("the table Import/" + m_result.edition + ".ini is missing. Is Vitre32 installed correctly?");
        ReadTable();
    }

    // Every section maps names to a file and, except for whole files, to the
    // name of a resource in it.
    void ReadTable()
    {
        std::istringstream lines(m_table.ToString());
        std::string line;
        std::string section;
        while (std::getline(lines, line)) {
            if (line.empty() || line[0] == '#' || line[0] == ';')
                continue;
            if (line[0] == '[') {
                section = line.substr(1, line.find(']') - 1);
                continue;
            }
            auto const equals = line.find('=');
            if (equals == std::string::npos)
                continue;
            Item item;
            std::istringstream names(line.substr(0, equals));
            for (std::string name; names >> name;)
                item.names.push_back(name);
            std::istringstream source(line.substr(equals + 1));
            source >> item.file >> item.resource >> item.position >> item.last;
            // Long names may contain spaces.
            if (section == "Sounds" || section == "Wallpapers" || section == "Fonts")
                item.names = { line.substr(0, line.find_last_not_of(' ', equals - 1) + 1) };
            m_items[section].push_back(std::move(item));
        }
    }

    // HIVEDEF.INF, or the compressed name of a file: SHELL32.DL_.
    static std::string PackedName(std::string name, bool plainInf)
    {
        if (!(plainInf && name.ends_with(".inf")) && !name.empty())
            name.back() = '_';
        std::transform(name.begin(), name.end(), name.begin(), [](char c) { return c >= 'a' && c <= 'z' ? char(c - 32) : c; });
        return name;
    }

    void Unpack()
    {
        Report("Unpacking files from the ISO", 5);
        std::set<std::string> names { "I386/HIVEDEF.INF" };
        for (auto const& [section, items] : m_items) {
            for (auto const& item : items)
                names.insert("I386/" + PackedName(item.file, section != "SoundSchemes"));
        }
        auto const packed = m_work.Path() / "Packed";
        SevenZip::Extract(m_iso, { names.begin(), names.end() }, packed);
        Report("Unpacking files from the ISO", 25);
        std::vector<fs::path> cabinets;
        for (auto const& entry : fs::directory_iterator(packed)) {
            if (entry.path().string().ends_with('_') && entry.symlink_status().type() == fs::file_type::regular)
                cabinets.push_back(entry.path());
        }
        SevenZip::ExpandAll(cabinets, m_work.Path() / "Files");
        for (auto const* directory : { "Packed", "Files" }) {
            std::error_code ec;
            for (fs::directory_iterator it(m_work.Path() / directory, ec), end; !ec && it != end; it.increment(ec))
                m_files.emplace(ToLower(it->path().filename().string()), it->path());
        }
    }

    std::vector<std::uint8_t> Read(std::string const& name) const
    {
        auto const found = m_files.find(ToLower(name));
        if (found == m_files.end())
            throw Error("the ISO has no " + name);
        return ReadFile(found->second);
    }

    PortableExecutable const& Open(std::string const& name)
    {
        auto& program = m_programs[name];
        if (!program.resources) {
            program.data = Read(name);
            program.resources = std::make_unique<PortableExecutable>(program.data);
        }
        return *program.resources;
    }

    static PortableExecutable::Name ResourceName(std::string const& text)
    {
        bool const isNumber = !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; }) && text.size() < 7;
        return isNumber ? PortableExecutable::Name { std::uint32_t(std::stoi(text)), {} } : PortableExecutable::Name { 0, text };
    }

    // One missing file must not stop the others.
    template<typename F>
    void ForEach(char const* section, F const& convert)
    {
        for (auto const& item : m_items[section]) {
            try {
                convert(item);
            } catch (Error const& error) {
                Problem((item.names.empty() ? item.file : item.names[0]) + ": " + error.what());
            }
        }
    }

    static void Link(fs::path const& directory, std::vector<std::string> const& names, std::string const& suffix)
    {
        for (std::size_t i = 1; i < names.size(); ++i) {
            std::error_code ec;
            fs::remove(directory / (names[i] + suffix), ec);
            fs::create_symlink(names[0] + suffix, directory / (names[i] + suffix), ec);
        }
    }

    // See XdgPaths::IconTheme().
    fs::path IconTheme() const { return m_out / "Icons" / ("Vitre32-" + m_result.edition); }

    // One picture out of a row of them.
    Image FromStrip(std::string const& file, std::string const& resource, int position, int size)
    {
        auto const data = Open(file).Find({ PortableExecutable::Bitmap, {} }, ResourceName(resource));
        if (!data)
            throw Error(file + " has no bitmap " + resource);
        auto const strip = ReadDib(*data);
        if (strip.height != size || position < 0 || (position + 1) * size > strip.width)
            throw Error(file + " has another bitmap " + resource + " than expected");
        Image image(size, size);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                auto const pixel = strip.At(position * size + x, y);
                image.At(x, y) = pixel == 0xffff00ff ? 0 : pixel; // magenta stands for nothing
            }
        }
        return image;
    }

    void Icons()
    {
        static constexpr int sizes[] = { 16, 24, 32, 48 };
        auto const theme = IconTheme();
        std::string directories;
        std::string sections;
        for (int const size : sizes) {
            auto const name = std::to_string(size) + "x" + std::to_string(size);
            fs::create_directories(theme / name);
            directories += (directories.empty() ? "" : ",") + name;
            sections += "\n[" + name + "]\nSize=" + std::to_string(size) + "\nType=" + (size == 48 ? "Threshold\nThreshold=16\n" : "Fixed\n");
        }
        ForEach("Icons", [&](Item const& item) {
            auto const images = ReadGroup(Open(item.file), ResourceName(item.resource), false);
            if (images.empty())
                throw Error(item.file + " has no icon " + item.resource);
            for (int const size : sizes) {
                auto const* image = size == 24 ? nullptr : Best(images, size); // nobody has these
                if (!image)
                    continue; // the theme lookup scales another
                auto const directory = theme / (std::to_string(size) + "x" + std::to_string(size));
                WritePng(*image, directory / (item.names[0] + ".png"));
                Link(directory, item.names, ".png");
            }
        });
        ForEach("Strips", [&](Item const& item) {
            WritePng(FromStrip(item.file, item.resource, item.position, 16), theme / "16x16" / (item.names[0] + ".png"));
            Link(theme / "16x16", item.names, ".png");
        });
        ForEach("LargeStrips", [&](Item const& item) {
            WritePng(FromStrip(item.file, item.resource, item.position, 32), theme / "32x32" / (item.names[0] + ".png"));
        });
        ForEach("Toolbar", [&](Item const& item) {
            // Those of Windows XP are larger.
            int const size = m_result.edition == "2000" ? 16 : 24;
            auto const directory = theme / (std::to_string(size) + "x" + std::to_string(size));
            WritePng(FromStrip(item.file, item.resource, item.last, size), directory / (item.names[0] + ".png"));
            WritePng(FromStrip(item.file, std::to_string(item.position), item.last, size), directory / (item.names[0] + "-hot.png"));
        });
        Write(theme / "index.theme", "[Icon Theme]\nName=Windows " + m_result.edition + "\nInherits=Vitre32,Adwaita,hicolor\nDirectories=" + directories + "\n" + sections);
    }

    void Cursors()
    {
        auto const directory = IconTheme() / "cursors";
        fs::create_directories(directory);
        // For those who want no shadows: see XdgPaths::CursorTheme().
        auto const plain = fs::path(IconTheme().string() + "-NoShadow") / "cursors";
        fs::create_directories(plain);
        Write(plain.parent_path() / "index.theme", "[Icon Theme]\nName=Windows " + m_result.edition + " (no shadow)\nInherits=Vitre32-" + m_result.edition + "\n");
        ForEach("Cursors", [&](Item const& item) {
            Animation animation;
            if (!item.resource.empty()) {
                animation.frames.push_back({ ReadGroup(Open(item.file), ResourceName(item.resource), true), 0 });
            } else {
                auto const data = Read(item.file);
                if (Bytes(data).StartsWith("RIFF"))
                    animation = ReadAni(data);
                else
                    animation.frames.push_back({ ReadIco(data), 0 });
            }
            WriteXcursor(animation, plain / item.names[0]);
            Link(plain, item.names, "");
            // Those that Windows inverts what is below with have none.
            if (item.names[0] != "text" && item.names[0] != "crosshair") {
                for (auto& frame : animation.frames) {
                    if (frame.images.empty())
                        continue;
                    auto const* best = Best(frame.images, 32);
                    frame.images = { WithShadow(best ? *best : frame.images.front()) };
                }
            }
            WriteXcursor(animation, directory / item.names[0]);
            Link(directory, item.names, "");
        });
    }

    void Copy(std::string const& file, fs::path const& to)
    {
        fs::create_directories(to.parent_path());
        auto const data = Read(file);
        Write(to, { reinterpret_cast<char const*>(data.data()), data.size() });
    }

    void Files(char const* section)
    {
        ForEach(section, [&](Item const& item) { Copy(item.file, m_out / section / item.names[0]); });
    }

    // Windows makes the bold letters of these itself, in a way of its own.
    void PixelFonts()
    {
        ForEach("BoldFonts", [&](Item const& item) {
            WriteTrueType(Emboldened(PixelFont(item)), "Microsoft Sans Serif", true, m_out / "Fonts" / item.names[0]);
        });
        ForEach("ConsoleFonts", [&](Item const& item) {
            auto const font = PixelFont(item);
            WriteTrueType(font, "Terminal", false, m_out / "Fonts" / (item.names[0] + ".ttf"));
            WriteTrueType(Emboldened(font), "Terminal", true, m_out / "Fonts" / (item.names[0] + "bd.ttf"));
        });
    }

    void Wallpapers()
    {
        ForEach("Wallpapers", [&](Item const& item) {
            auto const to = m_out / "Wallpapers" / item.names[0];
            fs::create_directories(to.parent_path());
            if (to.extension() == ".png")
                WritePng(ReadBmp(Read(item.file)), to);
            else
                Copy(item.file, to);
        });
    }

    void Bitmaps()
    {
        fs::create_directories(m_out / "Bitmaps");
        ForEach("Bitmaps", [&](Item const& item) {
            // Those for web pages are whole files.
            bool const isFile = item.resource.ends_with(".BMP");
            auto const data = Open(item.file).Find({ isFile ? PortableExecutable::Html : PortableExecutable::Bitmap, {} }, ResourceName(item.resource));
            if (!data)
                throw Error(item.file + " has no bitmap " + item.resource);
            auto const to = m_out / "Bitmaps" / (item.names[0] + ".png");
            fs::create_directories(to.parent_path());
            WritePng(isFile ? ReadBmp(*data) : ReadDib(*data), to);
        });
    }

    void Schemes()
    {
        fs::create_directories(m_out / "Schemes");
        auto const inf = SetupInf::Parse(Read("hivedef.inf"));
        auto const save = [&](std::string const& name, ConfigFile const& scheme) {
            // Names come from the ISO and become the names of files.
            std::string file;
            for (char const c : name)
                file += c == '/' || c == '\0' ? '-' : c;
            if (file.empty() || file[0] == '.' || !scheme.Save(m_out / "Schemes" / (file + ".ini")))
                Problem("the color scheme " + name + " could not be saved");
        };
        for (auto const& value : inf.Values()) {
            if (!EqualsIgnoringCase(value.key, "Control Panel\\Appearance\\Schemes") || value.binary.empty())
                continue;
            try {
                save(value.name, ReadScheme(value.name, value.binary));
            } catch (Error const& error) {
                Problem("the color scheme " + value.name + ": " + error.what());
            }
        }
        // After the others, as one of them has the same name.
        save("Windows Standard", ReadDefaultScheme("Windows Standard", inf));
    }

    // Windows keeps AppEvents\Schemes\Apps\<program>\<event>\<scheme>, with
    // the name of a file, and AppEvents\Schemes\Names\<scheme>.
    void SoundSchemes()
    {
        std::map<std::string, std::string> names;
        std::map<std::string, ConfigFile> schemes;
        auto const read = [&](std::string const& file) {
            auto const contents = Read(file);
            auto const inf = SetupInf::Parse(contents);
            for (auto const& value : inf.Values()) {
                std::vector<std::string> parts;
                std::istringstream key(value.key);
                for (std::string part; std::getline(key, part, '\\');)
                    parts.push_back(part);
                if (parts.size() < 4 || !EqualsIgnoringCase(parts[0], "AppEvents") || !EqualsIgnoringCase(parts[1], "Schemes") || value.text.empty())
                    continue;
                if (parts.size() == 4 && EqualsIgnoringCase(parts[2], "Names")) {
                    names[parts[3]] = value.text;
                } else if (parts.size() == 6 && EqualsIgnoringCase(parts[2], "Apps") && (parts[3] == ".Default" || EqualsIgnoringCase(parts[3], "Explorer"))) {
                    auto const event = parts[4] == ".Default" ? "SystemDefault" : parts[4];
                    schemes[parts[5]].Set("Sounds", event, value.text.substr(value.text.find_last_of('\\') + 1));
                }
            }
        };
        read("hivedef.inf");
        ForEach("SoundSchemes", [&](Item const& item) { read(item.file); });
        // Windows 2000 has a sound for this, but does not use it by default.
        if (auto const logoff = "Windows Logoff Sound.wav"; fs::exists(m_out / "Sounds" / logoff) && !schemes[".Default"].Get("Sounds", "SystemExit"))
            schemes[".Default"].Set("Sounds", "SystemExit", logoff);
        // Browseui.dll registers this one itself.
        if (fs::exists(m_out / "Sounds/start.wav") && !schemes[".Default"].Get("Sounds", "Navigating"))
            schemes[".Default"].Set("Sounds", "Navigating", "start.wav");
        fs::create_directories(m_out / "SoundSchemes");
        for (auto const& [id, scheme] : schemes) {
            auto const name = names.find(id);
            if (name == names.end())
                continue; // .Current, the one in use
            if (name->second[0] == '.' || name->second.find('/') != std::string::npos || !scheme.Save(m_out / "SoundSchemes" / (name->second + ".ini")))
                Problem("the sound scheme " + name->second + " could not be saved");
        }
    }

    static void Write(fs::path const& path, std::string_view text)
    {
        std::ofstream file(path, std::ios::binary);
        if (!file.write(text.data(), std::streamsize(text.size())).flush())
            throw Error("could not write " + path.string());
    }

    void Finish()
    {
        ConfigFile manifest;
        manifest.Set("Import", "Edition", m_result.edition);
        manifest.Set("Import", "Format", FormatVersion);
        std::error_code absolute;
        manifest.Set("Import", "Iso", fs::absolute(m_iso, absolute).string());
        if (!manifest.Save(m_out / "Manifest.ini"))
            throw Error("could not write to " + m_out.string());
        m_result.directory = m_target / m_result.edition;
        std::error_code ec;
        fs::rename(m_result.directory, m_work.Path() / "Old", ec); // there may be none
        fs::rename(m_out, m_result.directory, ec);
        if (ec) {
            std::error_code ignored;
            fs::rename(m_work.Path() / "Old", m_result.directory, ignored);
            throw Error("could not write to " + m_result.directory.string());
        }
    }

    struct Item {
        std::vector<std::string> names;
        std::string file;
        std::string resource;
        int position { 0 }; // in a strip; for toolbars, the other strip
        int last { 0 };     // for toolbars, the position
    };

    BitmapFont PixelFont(Item const& item)
    {
        for (auto& font : ReadFon(Read(item.file))) {
            if (std::to_string(font.points) == item.resource)
                return font;
        }
        throw Error(item.file + " has no size of " + item.resource + " points");
    }


    fs::path m_iso;
    fs::path m_target;
    std::function<void(std::string const&, int)> m_progress;
    TemporaryDirectory m_work;
    fs::path m_out;
    ConfigFile m_table;
    std::map<std::string, std::vector<Item>> m_items;
    std::map<std::string, fs::path> m_files; // by the name in lower case
    std::map<std::string, Program> m_programs;
    Result m_result;
};

}

Result ImportIso(fs::path const& iso, fs::path const& target, std::function<void(std::string const&, int)> const& progress)
{
    try {
        return Importer(iso, target.empty() ? XdgPaths::DataHome() / "Vitre32" / "Windows" : target, progress).Run();
    } catch (fs::filesystem_error const& error) {
        throw Error(error.what());
    }
}

static std::vector<fs::path> FindIsos()
{
    std::vector<fs::path> found;
    auto const home = XdgPaths::Home();
    auto const look = [&](fs::path const& directory, auto const& self, int depth) -> void {
        std::error_code ec;
        for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code ignored;
            if (ToLower(it->path().extension().string()) == ".iso" && it->is_regular_file(ignored))
                found.push_back(it->path());
            else if (depth > 0 && it->is_directory(ignored) && !it->is_symlink(ignored))
                self(it->path(), self, depth - 1);
        }
    };
    for (auto const* place : { "", "Documents", "Downloads", "Desktop" })
        look(home / place, look, *place ? 1 : 0);
    return found;
}

bool Update()
{
    auto const edition = XdgPaths::Edition();
    auto const directory = XdgPaths::DataHome() / "Vitre32/Windows" / edition;
    auto const manifest = ConfigFile::Load(directory / "Manifest.ini");
    if (!manifest || manifest->Get("Import", "Format") == FormatVersion || !IsSupported(edition))
        return false;
    // Older ones do not say where the ISO is.
    std::vector<fs::path> isos;
    if (auto const iso = manifest->Get("Import", "Iso"))
        isos.emplace_back(*iso);
    std::error_code ec;
    if (isos.empty() || !fs::is_regular_file(isos.front(), ec))
        isos = FindIsos();
    for (auto const& iso : isos) {
        if (Identify(iso) != edition)
            continue;
        ImportIso(iso);
        return true;
    }
    return false;
}

void DumpResources(fs::path const& program, fs::path const& directory)
{
    using PE = PortableExecutable;
    fs::create_directories(directory);
    auto const data = ReadFile(program);
    PE const file(data);
    auto const text = [](PE::Name const& name) { return name.text.empty() ? std::to_string(name.id) : name.text; };
    for (auto const type : { PE::GroupIcon, PE::GroupCursor, PE::Bitmap }) {
        for (auto const& name : file.Names({ std::uint32_t(type), {} })) {
            if (text(name).find('/') != std::string::npos)
                continue;
            try {
                if (type == PE::Bitmap) {
                    WritePng(ReadDib(*file.Find({ PE::Bitmap, {} }, name)), directory / ("Bitmap-" + text(name) + ".png"));
                    continue;
                }
                for (auto const& image : ReadGroup(file, name, type == PE::GroupCursor))
                    WritePng(image, directory / ((type == PE::GroupIcon ? "Icon-" : "Cursor-") + text(name) + "-" + std::to_string(image.width) + "-" + std::to_string(image.depth) + ".png"));
            } catch (Error const&) {
            }
        }
    }
}

}
