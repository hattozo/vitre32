// SPDX-License-Identifier: BSD-2-Clause
#include "Query.h"

#include <array>
#include <bit>
#include <cstring>
#include <optional>
#include <regex.h>

#ifdef __SSE2__
#    include <emmintrin.h>
#endif

namespace Vitre::Index {

static char SmallLetter(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }
static bool IsLetter(char c) { return c >= 'a' && c <= 'z'; }
static bool IsPlain(std::string_view text) { return std::ranges::none_of(text, [](char c) { return static_cast<unsigned char>(c) >= 0x80; }); }

static bool IsSame(char const* in, std::string_view small)
{
    for (std::size_t i = 0; i < small.size(); ++i) {
        if (SmallLetter(in[i]) != small[i])
            return false;
    }
    return true;
}

std::size_t FindIgnoringCase(std::string_view in, std::string_view small, std::size_t from)
{
    if (small.empty())
        return from <= in.size() ? from : std::string_view::npos;
    if (in.size() < small.size())
        return std::string_view::npos;
    std::size_t const last = in.size() - small.size();
    std::size_t at = from;
#ifdef __SSE2__
    // 16 places at once, where the first and the last letter fit. Bit 5 makes a letter
    // small; for other characters that would not be right.
    auto const mask = [](char c) { return _mm_set1_epi8(IsLetter(c) ? 0x20 : 0); };
    auto const firstMask = mask(small.front());
    auto const lastMask = mask(small.back());
    auto const first = _mm_set1_epi8(small.front());
    auto const end = _mm_set1_epi8(small.back());
    for (; at + 15 <= last; at += 16) {
        auto const a = _mm_loadu_si128(reinterpret_cast<__m128i const*>(in.data() + at));
        auto const b = _mm_loadu_si128(reinterpret_cast<__m128i const*>(in.data() + at + small.size() - 1));
        auto const fits = _mm_and_si128(_mm_cmpeq_epi8(_mm_or_si128(a, firstMask), first), _mm_cmpeq_epi8(_mm_or_si128(b, lastMask), end));
        for (auto bits = unsigned(_mm_movemask_epi8(fits)); bits; bits &= bits - 1) {
            auto const place = at + std::size_t(std::countr_zero(bits));
            if (IsSame(in.data() + place, small))
                return place;
        }
    }
#endif
    for (; at <= last; ++at) {
        if (SmallLetter(in[at]) == small.front() && IsSame(in.data() + at, small))
            return at;
    }
    return std::string_view::npos;
}

// Without tables of the system, which would depend on the language: Latin, Greek and
// Cyrillic letters.
static char32_t SmallOf(char32_t c)
{
    if (c < 0x80)
        return char32_t(SmallLetter(char(c)));
    if ((c >= 0xc0 && c <= 0xde && c != 0xd7) || (c >= 0x391 && c <= 0x3a9) || (c >= 0x410 && c <= 0x42f))
        return c + 32;
    if (c >= 0x400 && c <= 0x40f)
        return c + 80;
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14a && c <= 0x177) || (c >= 0x460 && c <= 0x4ff && !(c >= 0x482 && c <= 0x48b) && !(c >= 0x4c0 && c <= 0x4cf)) || (c >= 0x1e00 && c <= 0x1eff))
        return c | 1;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17e))
        return c & 1 ? c + 1 : c;
    return c;
}

std::string Small(std::string_view text)
{
    std::string small;
    small.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        auto const lead = static_cast<unsigned char>(text[i]);
        if (lead < 0x80) {
            small += SmallLetter(text[i++]);
            continue;
        }
        int const more = lead >= 0xf0 ? 3 : lead >= 0xe0 ? 2 : lead >= 0xc0 ? 1 : 0;
        // Names can be anything. What is no UTF-8 stays as it is.
        if (more == 1 || more == 2) {
            char32_t c = lead & (more == 1 ? 0x1f : 0x0f);
            bool isGood = i + std::size_t(more) < text.size();
            for (int k = 1; isGood && k <= more; ++k) {
                auto const next = static_cast<unsigned char>(text[i + std::size_t(k)]);
                isGood = (next & 0xc0) == 0x80;
                c = c << 6 | (next & 0x3f);
            }
            if (isGood) {
                c = SmallOf(c);
                if (c < 0x800) {
                    small += char(0xc0 | c >> 6);
                } else {
                    small += char(0xe0 | c >> 12);
                    small += char(0x80 | (c >> 6 & 0x3f));
                }
                small += char(0x80 | (c & 0x3f));
                i += std::size_t(more) + 1;
                continue;
            }
        }
        small += text[i++];
    }
    return small;
}

bool Query::FitsWildcard(std::string_view pattern, std::string_view name, bool matchCase)
{
    std::size_t p = 0;
    std::size_t n = 0;
    std::size_t star = std::string_view::npos;
    std::size_t behind = 0;
    while (n < name.size()) {
        if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            behind = n;
        } else if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == (matchCase ? name[n] : SmallLetter(name[n])))) {
            // One letter may have several bytes.
            if (pattern[p] == '?') {
                while (n + 1 < name.size() && (static_cast<unsigned char>(name[n + 1]) & 0xc0) == 0x80)
                    ++n;
            }
            ++p;
            ++n;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            n = ++behind;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*')
        ++p;
    return p == pattern.size();
}

Query::Query(std::string_view text, std::uint32_t options)
    : m_options(options)
{
    bool const matchCase = options & MatchCase;
    if (options & Regex) {
        if (text.empty())
            return;
        Term term;
        term.kind = Term::Kind::Expression;
        term.isInPath = options & MatchPath;
        term.text = text;
        m_groups.push_back({ term });
        return;
    }
    // Into words, of which quotes keep several together
    struct Word {
        std::string text;
        bool isQuoted { false };
        bool isNegated { false };
        bool isOr { false };
    };
    std::vector<Word> words;
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == ' ' || text[i] == '\t') {
            ++i;
            continue;
        }
        if (text[i] == '|') {
            words.push_back({ {}, false, false, true });
            ++i;
            continue;
        }
        Word word;
        if (text[i] == '!') {
            word.isNegated = true;
            ++i;
        }
        for (bool isInside = false; i < text.size() && (isInside || (text[i] != ' ' && text[i] != '\t' && text[i] != '|')); ++i) {
            if (text[i] == '"') {
                isInside = !isInside;
                word.isQuoted = true;
            } else {
                word.text += text[i];
            }
        }
        if (!word.text.empty())
            words.push_back(std::move(word));
    }
    std::vector<std::vector<Term>> groups { {} };
    for (auto const& word : words) {
        if (word.isOr) {
            if (!groups.back().empty())
                groups.emplace_back();
            continue;
        }
        Term term;
        term.isNegated = word.isNegated;
        term.isInPath = options & MatchPath;
        auto rest = word.text;
        auto const has = [&](std::string_view prefix) {
            if (rest.size() < prefix.size() || !IsSame(rest.data(), prefix))
                return false;
            rest.erase(0, prefix.size());
            return true;
        };
        if (has("ext:")) {
            term.kind = Term::Kind::Ending;
            for (std::size_t from = 0; from <= rest.size();) {
                auto const to = std::min(rest.find_first_of(";,", from), rest.size());
                if (auto ending = Small(rest.substr(from, to - from)); !ending.empty())
                    term.endings.push_back((ending.front() == '.' ? "" : ".") + ending);
                from = to + 1;
            }
            if (term.endings.empty())
                continue; // the user is still typing
        } else if (has("size:")) {
            term.kind = Term::Kind::Size;
            if (has(">="))
                term.comparison = 1;
            else if (has("<="))
                term.comparison = -1;
            else if (has(">"))
                term.comparison = 2;
            else if (has("<"))
                term.comparison = -2;
            char* end = nullptr;
            double const number = std::strtod(rest.c_str(), &end);
            if (end == rest.c_str() || !(number >= 0) || number > 1e18)
                continue;
            auto const unit = Small(end);
            double const factor = unit.starts_with("k") ? 0x1p10 : unit.starts_with("m") ? 0x1p20 : unit.starts_with("g") ? 0x1p30 : unit.starts_with("t") ? 0x1p40 : 1;
            term.size = std::uint64_t(std::min(number * factor, 1e19));
        } else if (has("file:")) {
            groups.back().push_back(term);
            groups.back().back().kind = Term::Kind::File;
            if (rest.empty())
                continue;
        } else if (has("folder:")) {
            groups.back().push_back(term);
            groups.back().back().kind = Term::Kind::Folder;
            if (rest.empty())
                continue;
        } else if (has("path:")) {
            term.isInPath = true;
            if (rest.empty())
                continue;
        }
        if (term.kind == Term::Kind::Substring) {
            term.text = matchCase ? rest : Small(rest);
            term.isPlain = IsPlain(term.text);
            term.isInPath = term.isInPath || rest.find('/') != std::string::npos;
            if (!word.isQuoted && rest.find_first_of("*?") != std::string::npos)
                term.kind = Term::Kind::Wildcard;
            else if (!term.isNegated && m_firstWord.empty())
                m_firstWord = Small(rest);
        }
        groups.back().push_back(std::move(term));
    }
    std::erase_if(groups, [](auto const& group) { return group.empty(); });
    m_groups = std::move(groups);
}

static bool IsWordAt(std::string_view text, std::size_t at, std::size_t length)
{
    auto const isPart = [](char c) { return (SmallLetter(c) >= 'a' && SmallLetter(c) <= 'z') || (c >= '0' && c <= '9') || static_cast<unsigned char>(c) >= 0x80; };
    return (at == 0 || !isPart(text[at - 1]) || !isPart(text[at])) && (at + length == text.size() || !isPart(text[at + length]) || !isPart(text[at + length - 1]));
}

// Each thread has one of its own, as the library lets only one at a time use it.
static bool FitsExpression(std::string const& text, std::string_view name, bool matchCase)
{
    struct Compiled {
        std::string text;
        bool matchCase { false };
        std::optional<regex_t> expression;
        ~Compiled() { Forget(); }
        void Forget()
        {
            if (expression)
                ::regfree(&*expression);
            expression.reset();
        }
    };
    thread_local Compiled s_compiled;
    if (s_compiled.text != text || s_compiled.matchCase != matchCase) {
        s_compiled.Forget();
        s_compiled.text = text;
        s_compiled.matchCase = matchCase;
        regex_t expression {};
        // Nothing fits what makes no sense.
        if (::regcomp(&expression, text.c_str(), REG_EXTENDED | REG_NOSUB | (matchCase ? 0 : REG_ICASE)) == 0)
            s_compiled.expression = expression;
    }
    thread_local std::string s_name;
    s_name = name;
    return s_compiled.expression && ::regexec(&*s_compiled.expression, s_name.c_str(), 0, nullptr, 0) == 0;
}

bool Query::FitsText(std::string_view name, Term const& term) const
{
    bool const matchCase = m_options & MatchCase;
    if (term.kind == Term::Kind::Expression)
        return FitsExpression(term.text, name, matchCase);
    std::string small;
    if (!term.isPlain && !matchCase) {
        if (IsPlain(name))
            return false;
        small = Small(name);
        name = small;
    }
    if (term.kind == Term::Kind::Wildcard)
        return FitsWildcard(term.text, name, matchCase || !term.isPlain);
    for (std::size_t from = 0;;) {
        auto const at = matchCase || !term.isPlain ? name.find(term.text, from) : FindIgnoringCase(name, term.text, from);
        if (at == std::string_view::npos)
            return false;
        if (!(m_options & WholeWord) || IsWordAt(name, at, term.text.size()))
            return true;
        from = at + 1;
    }
}

bool Query::Fits(FileTree const& tree, Id id, Term const& term) const
{
    using Kind = Term::Kind;
    switch (term.kind) {
    case Kind::File:
        return !tree.IsDirectory(id);
    case Kind::Folder:
        return tree.IsDirectory(id);
    case Kind::Size: {
        if (tree.IsDirectory(id))
            return false;
        auto const size = tree.SizeOf(id);
        switch (term.comparison) {
        case -2: return size < term.size;
        case -1: return size <= term.size;
        case 1: return size >= term.size;
        case 2: return size > term.size;
        default: return size == term.size;
        }
    }
    case Kind::Ending: {
        auto const name = tree.NameOf(id);
        return !tree.IsDirectory(id) && std::ranges::any_of(term.endings, [&](auto const& ending) {
            return name.size() > ending.size() && (IsPlain(ending) ? IsSame(name.data() + name.size() - ending.size(), ending) : Small(name).ends_with(ending));
        });
    }
    default:
        return term.isInPath ? FitsText(tree.PathOf(id), term) : FitsText(tree.NameOf(id), term);
    }
}

bool Query::Matches(FileTree const& tree, Id id) const
{
    if (m_groups.empty())
        return true;
    return std::ranges::any_of(m_groups, [&](auto const& group) { return std::ranges::all_of(group, [&](auto const& term) { return Fits(tree, id, term) != term.isNegated; }); });
}

std::vector<Id> Query::Run(FileTree const& tree, Id under, std::vector<Id> const& userRoots) const
{
    auto const isAllowed = [&](Id id) {
        if (id == FileTree::Root || !tree.IsThere(id) || id == under)
            return false;
        bool isUnder = under == FileTree::Root;
        bool isOfUser = !(m_options & OnlyOfUser);
        bool const noHidden = m_options & NoHidden;
        for (Id at = id; !(isUnder && isOfUser && !noHidden) && at != FileTree::Root; at = tree.ParentOf(at)) {
            if (at == under) {
                isUnder = true;
                if (isOfUser)
                    break; // hidden folders above this one don't matter
            }
            if (noHidden && tree.NameOf(at).starts_with('.'))
                return false;
            if (!isOfUser && std::ranges::find(userRoots, at) != userRoots.end()) {
                isOfUser = true;
                if (isUnder)
                    break;
            }
        }
        return isUnder && isOfUser;
    };
    if (m_groups.empty() && under == FileTree::Root && !(m_options & (NoHidden | OnlyOfUser))) {
        std::vector<Id> all;
        all.reserve(tree.Files() + tree.Folders());
        for (Id id = 1; id < tree.Size(); ++id) {
            if (tree.IsThere(id))
                all.push_back(id);
        }
        return all;
    }
    // One word in all names is by far the fastest to look for: through the block of all
    // names, without looking at the entries.
    Term const* word = nullptr;
    if (m_groups.size() == 1) {
        for (auto const& term : m_groups[0]) {
            if (term.kind == Term::Kind::Substring && !term.isNegated && !term.isInPath && term.isPlain && (!word || term.text.size() > word->text.size()))
                word = &term;
        }
    }
    auto const small = word ? Small(word->text) : std::string();
    bool const isOnlyWord = word && m_groups[0].size() == 1 && !(m_options & (MatchCase | WholeWord));
    std::array<std::vector<Id>, 8> found;
    InParallel(tree.Size(), [&](std::size_t from, std::size_t to, std::size_t worker) {
        auto& mine = found[worker];
        if (!word) {
            for (auto id = from; id < to; ++id) {
                if (tree.IsThere(Id(id)) && Matches(tree, Id(id)) && isAllowed(Id(id)))
                    mine.push_back(Id(id));
            }
            return;
        }
        auto const& starts = tree.Starts();
        auto const names = tree.Names().substr(0, starts[to]);
        auto id = from;
        for (std::size_t at = starts[from]; (at = FindIgnoringCase(names, small, at)) != std::string_view::npos; at = starts[id]) {
            // Which name is that in? The next one is mostly near.
            std::size_t step = 1;
            auto low = id;
            while (low + step < to && starts[low + step] <= at) {
                low += step;
                step *= 2;
            }
            id = std::size_t(std::upper_bound(starts.begin() + std::ptrdiff_t(low), starts.begin() + std::ptrdiff_t(std::min(low + step, to)) + 1, std::uint32_t(at)) - starts.begin()) - 1;
            if (tree.IsThere(Id(id)) && (isOnlyWord || Matches(tree, Id(id))) && isAllowed(Id(id)))
                mine.push_back(Id(id));
            if (++id >= to)
                break;
        }
    });
    std::size_t count = 0;
    for (auto const& part : found)
        count += part.size();
    std::vector<Id> all;
    all.reserve(count);
    for (auto const& part : found)
        all.insert(all.end(), part.begin(), part.end());
    return all;
}

// Sorts by a number, and by the name where that is the same.
static void SortByKey(std::vector<std::pair<std::uint64_t, Id>>& keys, std::vector<Id>& ids)
{
    constexpr std::size_t pieces = 8;
    auto const at = [&](std::size_t i) { return keys.begin() + std::ptrdiff_t(keys.size() * i / pieces); };
    if (keys.size() < 50000) {
        std::sort(keys.begin(), keys.end());
    } else {
        std::vector<std::thread> threads;
        for (std::size_t i = 0; i < pieces; ++i)
            threads.emplace_back([&, i] { std::sort(at(i), at(i + 1)); });
        for (auto& thread : threads)
            thread.join();
        for (std::size_t width = 1; width < pieces; width *= 2) {
            threads.clear();
            for (std::size_t i = 0; i < pieces; i += 2 * width)
                threads.emplace_back([&, i, width] { std::inplace_merge(at(i), at(i + width), at(i + 2 * width)); });
            for (auto& thread : threads)
                thread.join();
        }
    }
    for (std::size_t i = 0; i < keys.size(); ++i)
        ids[i] = keys[i].second;
}

static void SortByName(FileTree const& tree, std::vector<Id>& found)
{
    // Those with a place in the order of all, and the few that are newer. These have the
    // highest numbers, and what was found is in the order of the numbers.
    auto const middle = std::lower_bound(found.begin(), found.end(), tree.Size() - tree.Unranked());
    std::vector<Id> newer(middle, found.end());
    found.erase(middle, found.end());
    if (found.size() + newer.size() == tree.Files() + tree.Folders() - 1 && tree.Holes() == 0 && newer.empty()) {
        // That is all there is, except the root, which has no name and so is the first.
        std::copy(tree.ByName().begin() + 1, tree.ByName().end(), found.begin());
        return;
    }
    if (found.size() > tree.ByName().size() / 24) {
        // Faster than sorting: all names are in order already.
        std::vector<std::uint8_t> isFound(tree.Size());
        InParallel(found.size(), [&](std::size_t from, std::size_t to, std::size_t) {
            for (auto i = from; i < to; ++i)
                isFound[found[i]] = 1;
        });
        auto const& all = tree.ByName();
        std::array<std::vector<Id>, 8> parts;
        InParallel(all.size(), [&](std::size_t from, std::size_t to, std::size_t worker) {
            auto& mine = parts[worker];
            mine.reserve(std::min(found.size(), to - from));
            for (auto i = from; i < to; ++i) {
                if (isFound[all[i]])
                    mine.push_back(all[i]);
            }
        });
        auto out = found.begin();
        for (auto const& part : parts)
            out = std::copy(part.begin(), part.end(), out);
    } else {
        std::vector<std::pair<std::uint64_t, Id>> keys(found.size());
        for (std::size_t i = 0; i < found.size(); ++i)
            keys[i] = { tree.RankOf(found[i]), found[i] };
        SortByKey(keys, found);
    }
    auto const isLess = [&](Id a, Id b) { return FileTree::Compare(tree.NameOf(a), tree.NameOf(b)) < 0; };
    if (newer.empty())
        return;
    std::sort(newer.begin(), newer.end(), isLess);
    auto const old = std::ptrdiff_t(found.size());
    found.insert(found.end(), newer.begin(), newer.end());
    std::inplace_merge(found.begin(), found.begin() + old, found.end(), isLess);
}

// Only the first ones are looked at, so the others need no order.
static void SortByFit(FileTree const& tree, std::vector<Id>& found, std::string const& word, Id home)
{
    constexpr std::ptrdiff_t s_most = 5000;
    std::vector<std::pair<std::uint64_t, Id>> keys(found.size());
    bool const isPlain = IsPlain(word);
    InParallel(found.size(), [&](std::size_t from, std::size_t to, std::size_t) {
        for (auto i = from; i < to; ++i) {
            auto const id = found[i];
            auto name = tree.NameOf(id);
            std::string small;
            if (!isPlain)
                name = small = Small(name);
            auto const at = word.empty() ? 0 : FindIgnoringCase(name, word);
            std::uint64_t depth = 0;
            bool isAtHome = home == None;
            for (Id up = id; up != FileTree::Root; up = tree.ParentOf(up)) {
                ++depth;
                isAtHome = isAtHome || up == home;
            }
            // The name itself, its beginning, the beginning of a word, or anywhere. Of the
            // same kind, the user's own files come before those of other disks, and then
            // what isn't as deep and what is newer.
            auto const isLetter = [&](std::size_t place) { return IsLetter(SmallLetter(name[place])) || static_cast<unsigned char>(name[place]) >= 0x80; };
            std::uint64_t const rank = at == 0 ? (name.size() == word.size() || (name[word.size()] == '.' && name.find('.', word.size() + 1) == std::string_view::npos) ? 0 : 1) : at != std::string_view::npos && !isLetter(at - 1) ? 2 : 3;
            keys[i] = { rank << 57 | std::uint64_t(!isAtHome) << 56 | std::min<std::uint64_t>(depth, 255) << 48 | (0xffffffff - std::uint64_t(tree.ModifiedOf(id))), id };
        }
    });
    if (std::ptrdiff_t(keys.size()) > s_most) {
        std::nth_element(keys.begin(), keys.begin() + s_most, keys.end());
        std::sort(keys.begin(), keys.begin() + s_most);
    } else {
        std::sort(keys.begin(), keys.end());
    }
    for (std::size_t i = 0; i < keys.size(); ++i)
        found[i] = keys[i].second;
}

// The first eight letters of what is behind the last dot, so that numbers have the order
// of the words
static std::uint64_t KeyOfEnding(std::string_view name)
{
    auto const dot = name.rfind('.');
    std::uint64_t key = 0;
    auto const ending = dot == std::string_view::npos || dot == 0 ? std::string_view() : name.substr(dot + 1);
    for (std::size_t i = 0; i < 8; ++i) {
        auto letter = i < ending.size() ? static_cast<unsigned char>(ending[i]) : 0;
        if (letter >= 'A' && letter <= 'Z')
            letter = static_cast<unsigned char>(letter + 32);
        key = key << 8 | letter;
    }
    return key;
}

void SortFound(FileTree const& tree, std::vector<Id>& found, Sort sort, bool isDescending, std::string const& word, Id home)
{
    if (sort == Sort::Best) {
        SortByFit(tree, found, word, home);
        return;
    }
    // By name first, which then decides between those that are the same otherwise
    SortByName(tree, found);
    if (sort != Sort::Name) {
        std::vector<std::pair<std::uint64_t, Id>> keys(found.size());
        std::vector<std::uint32_t> folders; // the place of each directory
        if (sort == Sort::Path) {
            // All directories as in a tree that is open: each before what is in it, and
            // those of one directory by name
            std::vector<std::pair<std::uint64_t, Id>> children;
            children.reserve(tree.Folders());
            for (auto const& directory : tree.Directories()) {
                if (directory.entry != None && directory.entry != FileTree::Root)
                    children.emplace_back(std::uint64_t(tree.ParentOf(directory.entry)) << 32 | tree.RankOf(directory.entry), directory.entry);
            }
            std::vector<Id> ordered(children.size());
            SortByKey(children, ordered);
            folders.assign(tree.Size(), 0);
            std::vector<Id> waiting { FileTree::Root };
            for (std::uint32_t place = 0; !waiting.empty(); ++place) {
                auto const id = waiting.back();
                waiting.pop_back();
                folders[id] = place;
                auto const first = std::ranges::lower_bound(children, std::uint64_t(id) << 32, {}, [](auto const& child) { return child.first; });
                auto last = first;
                while (last != children.end() && last->first >> 32 == id)
                    ++last;
                for (auto it = last; it != first;)
                    waiting.push_back((--it)->second);
            }
        }
        for (std::size_t i = 0; i < found.size(); ++i) {
            auto const id = found[i];
            std::uint64_t key = 0;
            switch (sort) {
            case Sort::Path:
                key = folders[tree.ParentOf(id)];
                break;
            case Sort::Size:
                key = tree.IsDirectory(id) ? 0 : tree.SizeOf(id) + 1;
                break;
            case Sort::Modified:
                key = std::uint64_t(tree.ModifiedOf(id));
                break;
            case Sort::Extension:
                key = tree.IsDirectory(id) ? 0 : KeyOfEnding(tree.NameOf(id));
                break;
            case Sort::Best:
            case Sort::Name:
                break;
            }
            // The place by name in the lower half, where a number has the room for it
            if (sort == Sort::Path || sort == Sort::Modified)
                key = key << 32 | i;
            keys[i] = { key, id };
        }
        if (sort == Sort::Size || sort == Sort::Extension) {
            // The size needs all of the number, so equal ones are put in order afterwards.
            for (std::size_t i = 0; i < keys.size(); ++i)
                keys[i].second = Id(i);
            auto const before = found;
            SortByKey(keys, found);
            for (auto& id : found)
                id = before[id];
        } else {
            SortByKey(keys, found);
        }
    }
    if (isDescending)
        std::ranges::reverse(found);
}

}
