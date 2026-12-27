// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "FileTree.h"

#include <string>
#include <vector>

namespace Vitre::Index {

// What someone has typed to find files: words that all have to be in the name, in any
// order, and
//   "a b"        words together         a|b     either of them      !a      not this
//   *.txt a?c    the whole name         a/b     with a slash, the path
//   ext:jpg;png  the ending             file:   folder:             path:a  in the path
//   size:>10mb   size:<=1kb             or one word of it alone
class Query {
public:
    enum Option : std::uint32_t {
        MatchCase = 1,
        WholeWord = 2,
        MatchPath = 4,
        Regex = 8,
        NoHidden = 16,  // nor what is in hidden folders
        OnlyOfUser = 32, // what is below the home folder, or on other disks than the system's
        FromStart = 64,  // the best ones first, for the start menu
    };
    explicit Query(std::string_view text, std::uint32_t options = 0);

    // Everything that fits, by number. `under` is a folder, or Root for all. The mutex of
    // the tree has to be held shared.
    std::vector<Id> Run(FileTree const&, Id under = FileTree::Root, std::vector<Id> const& userRoots = {}) const;
    bool Matches(FileTree const&, Id) const;
    bool IsEmpty() const { return m_groups.empty(); }
    // The first words, without anything else
    std::string const& FirstWord() const { return m_firstWord; }

    static bool FitsWildcard(std::string_view pattern, std::string_view name, bool matchCase);

private:
    struct Term {
        enum class Kind { Substring, Wildcard, Ending, File, Folder, Size, Expression } kind { Kind::Substring };
        bool isNegated { false };
        bool isInPath { false };
        bool isPlain { true }; // only ASCII
        std::string text;      // small letters, unless they matter
        std::vector<std::string> endings;
        int comparison { 0 }; // -2 <, -1 <=, 0 =, 1 >=, 2 >
        std::uint64_t size { 0 };
    };
    bool Fits(FileTree const&, Id, Term const&) const;
    bool FitsText(std::string_view, Term const&) const;

    std::vector<std::vector<Term>> m_groups; // one of these, and all in it
    std::uint32_t m_options;
    std::string m_firstWord;
};

// Finds small letters of ASCII in text of any case. Returns npos if they aren't there.
std::size_t FindIgnoringCase(std::string_view in, std::string_view small, std::size_t from = 0);
// All small, also beyond ASCII
std::string Small(std::string_view);

enum class Sort : std::uint8_t { Name, Path, Size, Modified, Best, Extension };
// Puts what was found in order. Best: what begins with the word, then where one does, and
// what is below `home` before others.
void SortFound(FileTree const&, std::vector<Id>&, Sort, bool isDescending, std::string const& word = {}, Id home = None);

}
