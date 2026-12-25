// SPDX-License-Identifier: BSD-2-Clause
#include "ProgramFile.h"

#include <LibVitreImport/Image.h>

#include <QFile>
#include <QPixmap>

namespace Vitre {

static bool HasEnding(QFileInfo const& file, std::initializer_list<char const*> endings)
{
    auto const suffix = file.suffix();
    return std::any_of(endings.begin(), endings.end(), [&](auto const* ending) { return suffix.compare(QLatin1String(ending), Qt::CaseInsensitive) == 0; });
}

// Without reading all of it, as installers can be very large.
template<typename Function>
static void WithContents(QFileInfo const& info, Function const& function)
{
    QFile file(info.filePath());
    if (!info.isFile() || !file.open(QIODevice::ReadOnly) || file.size() == 0)
        return;
    if (auto const* data = file.map(0, file.size()))
        function(Import::Bytes(std::span(data, std::size_t(file.size()))));
}

ProgramType ProgramTypeOf(QFileInfo const& info)
{
    if (!info.isFile())
        return ProgramType::None;
    if (HasEnding(info, { "exe", "msi", "bat", "cmd", "scr" }))
        return ProgramType::Windows;
    if (HasEnding(info, { "sh", "run" }))
        return ProgramType::Script;
    QFile file(info.filePath());
    // Anything else could be a pipe, and only these are small to look at.
    if (!file.open(QIODevice::ReadOnly))
        return ProgramType::None;
    auto const start = file.read(4);
    if (start == "\x7f"
                 "ELF") {
        auto const details = ReadProgramDetails(info);
        using Kind = Import::ProgramDetails::Kind;
        return details && (details->kind == Kind::Window || details->kind == Kind::Console) ? ProgramType::Unix : ProgramType::None;
    }
    // A file without an ending has no other use. Those with one, such as ".py",
    // are more often read than run, until they are made executable.
    return start.startsWith("#!") && (info.isExecutable() || info.suffix().isEmpty()) ? ProgramType::Script : ProgramType::None;
}

std::optional<Import::ProgramDetails> ReadProgramDetails(QFileInfo const& info)
{
    std::optional<Import::ProgramDetails> details;
    WithContents(info, [&](Import::Bytes const& data) { details = Import::ReadProgramDetails(data); });
    return details;
}

QIcon ReadProgramIcon(QFileInfo const& info)
{
    QIcon icon;
    if (!HasEnding(info, { "exe", "scr" }))
        return icon;
    WithContents(info, [&](Import::Bytes const& data) {
        try {
            Import::PortableExecutable const program(data);
            auto const names = program.Names({ Import::PortableExecutable::GroupIcon, {} });
            if (names.empty())
                return;
            auto const images = Import::ReadGroup(program, names.front(), false);
            // Only the best of each size.
            for (auto const& image : images) {
                if (image.width != image.height || Import::Best(images, image.width) != &image)
                    continue;
                QImage const view(reinterpret_cast<uchar const*>(image.pixels.data()), image.width, image.height, QImage::Format_ARGB32);
                icon.addPixmap(QPixmap::fromImage(view.copy()));
            }
        } catch (Import::Error const&) {
        }
    });
    return icon;
}

}
