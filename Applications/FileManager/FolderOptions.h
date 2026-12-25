// SPDX-License-Identifier: BSD-2-Clause
#pragma once

class QWidget;

namespace Vitre {

// What Folder Options in Explorer's Tools menu decides, in [FileManager].
struct FolderOptions {
    bool webView { true };     // the page beside the files, with their description
    bool ownWindow { false };  // folders open in windows of their own
    bool singleClick { false }; // is enough to open something

    bool confirmsDelete { true }; // before files go to the Recycle Bin, in Windows Vista

    static FolderOptions Load();
};

void ShowFolderOptions(QWidget* parent);

}
