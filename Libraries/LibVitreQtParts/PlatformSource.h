// SPDX-License-Identifier: BSD-2-Clause
// What the part `PlatformTheme` asks the plugin for, which knows all about Vitre32 and only
// what is public of Qt. Raise QtParts::Interface after a change.
#pragma once

#include <QFont>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>

class QWindow;

namespace Vitre {

// What a program wants of its file dialog
struct FileDialogRequest {
    enum class Mode { Open, OpenSeveral, Save, Directory } mode { Mode::Open };
    QString title;         // empty for the usual ones
    QStringList filters;   // "Pictures (*.png *.jpg)"
    int filter { 0 };
    QString defaultSuffix;
    bool confirmOverwrite { true };
    QString acceptLabel;   // empty for the usual one
    QUrl directory;
    QUrl file;
};

class FileDialogSource {
public:
    virtual ~FileDialogSource() = default;
    virtual void Show(Qt::WindowFlags, Qt::WindowModality, QWindow* parent) = 0; // only prepares it
    virtual void ShowNow() = 0;
    virtual void Exec() = 0;
    virtual void Hide() = 0;
    virtual void SetDirectory(QString const&) = 0;
    virtual QString Directory() const = 0;
    virtual void SetName(QString const&) = 0;
    virtual QStringList Files() const = 0;
    virtual void SetFilter(int) = 0;
    virtual int CurrentFilter() const = 0;

    std::function<void()> accepted;
    std::function<void()> rejected;
    std::function<void(QString const&)> currentChanged;
    std::function<void(QString const&)> directoryChanged;
    std::function<void(int)> filterChanged;
};

class PlatformSource {
public:
    virtual ~PlatformSource() = default;

    enum class Colors { System, ToolTip, Menu };
    virtual QPalette const& Palette(Colors) const = 0;
    enum class Letters { System, Title, Menu, Fixed };
    virtual QFont const& Font(Letters) const = 0;
    virtual bool IsDark() const = 0;
    virtual QStringList StyleNames() const = 0;
    virtual QString IconTheme() const = 0;
    virtual QStringList IconPaths(QStringList const& usual) const = 0;
    virtual int DoubleClickTime() const = 0;
    virtual int CursorBlink() const = 0;
    virtual bool HasFileDialog() const = 0;
    virtual std::unique_ptr<FileDialogSource> MakeFileDialog(FileDialogRequest const&) = 0;

    std::function<void()> changed; // the part sets it
};

}

// extern "C" QPlatformTheme* VitrePlatformTheme(std::unique_ptr<Vitre::PlatformSource>*);
