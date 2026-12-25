// SPDX-License-Identifier: BSD-2-Clause
#include "RegistryHive.h"

namespace Vitre::Import {

namespace {

class Hive {
public:
    explicit Hive(Bytes data)
        : m_data(data)
    {
        if (!data.StartsWith("regf"))
            throw Error("this is no file of the registry");
    }

    std::uint32_t Root() const { return m_data.U32(36); }

    std::string NameOf(std::uint32_t key) const
    {
        auto const cell = Cell(key);
        if (!cell.StartsWith("nk"))
            throw Error("a key of the registry is broken");
        return Name(cell.Slice(76, cell.U16(72)), cell.U16(2) & 0x20);
    }

    std::vector<std::uint32_t> Children(std::uint32_t key)
    {
        std::vector<std::uint32_t> children;
        auto const cell = Cell(key);
        if (cell.U32(20) > 0)
            ReadList(cell.U32(28), children, 0);
        return children;
    }

    void ReadValues(std::uint32_t key, std::string const& path, std::vector<SetupInf::Value>& values)
    {
        auto const cell = Cell(key);
        std::uint32_t const count = cell.U32(36);
        if (count == 0)
            return;
        auto const list = Cell(cell.U32(40));
        for (std::uint32_t i = 0; i < count; ++i) {
            Visit();
            auto const value = Cell(list.U32(4 * std::size_t(i)));
            if (!value.StartsWith("vk"))
                throw Error("a value of the registry is broken");
            std::uint32_t size = value.U32(4);
            // Up to four bytes are where the place of longer ones would be.
            bool const isShort = size >> 31;
            size &= 0x7fffffff;
            if (size > 16344)
                continue; // these are in several pieces, and nothing here needs them
            auto const data = isShort ? value.Slice(8, std::min(size, 4u)) : size ? Cell(value.U32(8)).Slice(0, size) : Bytes();
            SetupInf::Value read { path, Name(value.Slice(20, value.U16(2)), value.U16(16) & 1), {}, {} };
            switch (value.U32(12)) {
            case 1: // text, and text with variables
            case 2:
                read.text = FromUtf16(data, 0, data.Size() / 2);
                break;
            case 4:
                read.text = data.Size() == 4 ? std::to_string(data.U32(0)) : "";
                break;
            default:
                read.binary.assign(data.Data(), data.Data() + data.Size());
            }
            values.push_back(std::move(read));
        }
    }

    void ReadAll(std::uint32_t key, std::string const& path, std::vector<SetupInf::Value>& values, int depth)
    {
        if (depth > 64)
            throw Error("the registry has too many levels");
        ReadValues(key, path, values);
        for (auto const child : Children(key)) {
            Visit();
            ReadAll(child, path + "\\" + NameOf(child), values, depth + 1);
        }
    }

private:
    // Keys may lead in circles.
    void Visit()
    {
        if (++m_visited > 200000)
            throw Error("the registry is too large");
    }

    Bytes Cell(std::uint32_t at) const
    {
        std::size_t const offset = std::size_t(at) + 4096;
        std::int64_t const size = -std::int64_t(m_data.I32(offset));
        if (size < 4)
            throw Error("the registry refers to something that was deleted");
        return m_data.Slice(offset + 4, std::size_t(size) - 4);
    }

    static std::string Name(Bytes data, bool isLatin)
    {
        if (!isLatin)
            return FromUtf16(data, 0, data.Size() / 2);
        std::vector<std::uint8_t> wide;
        for (std::size_t i = 0; i < data.Size(); ++i) {
            wide.push_back(data.U8(i));
            wide.push_back(0);
        }
        return FromUtf16(wide, 0, data.Size());
    }

    void ReadList(std::uint32_t at, std::vector<std::uint32_t>& children, int depth)
    {
        auto const list = Cell(at);
        std::size_t const count = list.U16(2);
        bool const isTree = list.StartsWith("ri");
        std::size_t const step = list.StartsWith("lf") || list.StartsWith("lh") ? 8 : 4;
        if ((step == 4 && !isTree && !list.StartsWith("li")) || depth > 4)
            throw Error("a list of the registry is broken");
        for (std::size_t i = 0; i < count; ++i) {
            Visit();
            if (isTree)
                ReadList(list.U32(4 + 4 * i), children, depth + 1);
            else
                children.push_back(list.U32(4 + step * i));
        }
    }

    Bytes m_data;
    int m_visited { 0 };
};

}

SetupInf ReadHive(Bytes data, std::string_view path)
{
    Hive hive(data);
    auto key = hive.Root();
    std::vector<SetupInf::Value> values;
    for (std::size_t from = 0; from < path.size();) {
        auto const end = std::min(path.find('\\', from), path.size());
        auto const name = path.substr(from, end - from);
        bool found = false;
        for (auto const child : hive.Children(key)) {
            if (EqualsIgnoringCase(hive.NameOf(child), name)) {
                key = child;
                found = true;
                break;
            }
        }
        if (!found)
            return {};
        from = end + 1;
    }
    hive.ReadAll(key, std::string(path), values, 0);
    return SetupInf(std::move(values));
}

}
