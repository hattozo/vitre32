// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QRadioButton;
class QSlider;

namespace Vitre {

// The pages of Mouse Properties. The compositor does what [Mouse] says, and the
// platform theme tells Qt programs the time between the clicks.
class ButtonsTab final : public SettingsTab {
    Q_OBJECT
public:
    ButtonsTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

protected:
    bool eventFilter(QObject*, QEvent*) override;

private:
    void ArrangeLikeXp();
    void ChooseLockTime();
    void PrepareTest(); // the folder that opens with a double-click
    bool IsLeftHanded() const;
    void ShowHand();
    int Time() const; // of a double-click, in milliseconds

    // Either this one (since Windows XP) or the others are there.
    QCheckBox* m_switch { nullptr };
    QCheckBox* m_clickLock { nullptr };
    int m_lockTime { 1200 }; // milliseconds
    QRadioButton* m_right { nullptr };
    QRadioButton* m_left { nullptr };
    QLabel* m_leftUse { nullptr };
    QLabel* m_rightUse { nullptr };
    QLabel* m_picture;
    QRadioButton* m_single { nullptr };
    QRadioButton* m_double { nullptr };
    QSlider* m_speed;
    QLabel* m_test;
    qint64 m_lastClick { 0 };
    bool m_open { false };
};

class PointersTab final : public SettingsTab {
    Q_OBJECT
public:
    PointersTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    void ShowScheme();
    void ShowPointer();

    QComboBox* m_schemes;
    QLabel* m_preview;
    QListWidget* m_pointers;
    QCheckBox* m_shadow;
};

class MotionTab final : public SettingsTab {
    Q_OBJECT
public:
    MotionTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    QSlider* m_speed;
    QRadioButton* m_none;
    QRadioButton* m_accelerated;
};

}
