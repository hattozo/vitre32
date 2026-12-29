// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QElapsedTimer>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QWidget>

#include <memory>
#include <optional>

class QComboBox;

namespace Vitre {

namespace Boot {
class Scene;
struct Pictures;
}

// What is to be seen while the computer starts. SetUpLogin knows and changes it.
struct BootSettings {
    bool isPossible { false }; // installed, and with systemd
    bool hasLogin { false };   // our login screen, which the boot screen needs
    bool isOn { false };
    bool canHide { false }; // the boot loader is a known one
    bool isQuiet { false }; // the kernel says nothing before the boot screen
    bool isPlain { false }; // the files of its version lack the pictures
    bool isOutdated { false }; // the user has newer files than the boot screen
    QString version {}; // that was chosen for it; empty for that of the login screen

    static BootSettings Read();
    // What root has to do for these choices. Empty if that is how it is already.
    QStringList CommandFor(bool isOnThen, bool isQuietThen, std::optional<QString> const& versionThen = std::nullopt) const;
    // The versions to choose from: that of the login screen, whose data is empty, and all
    // that were imported
    void Fill(QComboBox&) const;
    // The version that a choice there means
    static QString EditionOf(QString const& version) { return version.isEmpty() ? Edition() : version; }
    // Why something can't be changed, for the user. Empty if everything can.
    QString Problem() const;
    // Whether there is something to do without another choice
    bool CanRenew() const { return isOn && isOutdated; }
    static QString Edition(); // of the login screen
};

// The boot screen of a version, small and moving, as BootScreen would draw it
class BootPreview final : public QWidget {
    Q_OBJECT
public:
    explicit BootPreview(QString const& edition, QWidget* parent = nullptr);
    ~BootPreview() override;
    void SetEdition(QString const&);
    void SetIsOn(bool); // Without it, the screen is black.
    bool IsReady() const { return m_scene != nullptr; }

private:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void Take();

    QString m_edition;
    QTemporaryDir m_directory;
    QProcess m_maker;
    std::unique_ptr<Boot::Pictures> m_pictures;
    std::unique_ptr<Boot::Scene> m_scene;
    QTimer m_timer;
    QElapsedTimer m_since;
    bool m_isOn { true };
};

}
