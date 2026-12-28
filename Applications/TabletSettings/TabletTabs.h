// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreCore/PenSettings.h>
#include <LibVitreSettings/SettingsWindow.h>

class QCheckBox;
class QComboBox;
class QLabel;
class QRadioButton;
class QSlider;
class QSpinBox;

namespace Vitre {

// A page that changes some of the settings of a pen. The others stay as they are.
class PenTab : public SettingsTab {
    Q_OBJECT
public:
    void Load(ConfigFile const&) final;
    void Save(ConfigFile&) final;
    void Defaults() final;

protected:
    virtual void Show(PenSettings const&) = 0;
    virtual void Take(PenSettings&) const = 0;
    void Changed()
    {
        if (!m_isShowing)
            Q_EMIT Modified();
    }

private:
    bool m_isShowing { false };
};

QLabel* Text(QWidget* parent, QString const& text, QRect const&, Qt::Alignment = Qt::AlignLeft | Qt::AlignTop);
QSlider* Slider(QWidget* parent, QRect const&, int steps, QString const& name);
// With what the buttons of a pen can do
QComboBox* ButtonChoice(QWidget* parent, QRect const&, QString const& name);

// Shows how hard the pen is pressed right now, anywhere in the window.
class PressureBar final : public QWidget {
    Q_OBJECT
public:
    explicit PressureBar(QWidget* parent);

protected:
    bool eventFilter(QObject*, QEvent*) override;
    void paintEvent(QPaintEvent*) override;

private:
    double m_pressure { 0 };
};

// What pressing harder does, as a curve
class FeelDialog final : public QDialog {
    Q_OBJECT
public:
    FeelDialog(int feel, QWidget* parent);
    int Feel() const;

protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    QRect m_area;
    QSlider* m_slider;
    double m_pressure { -1 };
};

// Of Windows 2000 and XP, after the windows that the drivers of tablets had there: for the
// tip of the pen or for the other end
class ClassicPenTab final : public PenTab {
    Q_OBJECT
public:
    enum class End { Tip, Eraser };
    explicit ClassicPenTab(End);

protected:
    void Show(PenSettings const&) override;
    void Take(PenSettings&) const override;
    void paintEvent(QPaintEvent*) override;

private:
    End m_end;
    QSlider* m_feel;
    QSlider* m_tilt { nullptr };
    QSlider* m_reach { nullptr };
    QComboBox* m_upper { nullptr };
    QComboBox* m_lower { nullptr };
    QCheckBox* m_erases { nullptr };
    QCheckBox* m_steady { nullptr };
    class PenPicture* m_picture;
};

// How the tablet and the screens belong together
class MappingTab final : public PenTab {
    Q_OBJECT
public:
    MappingTab();

protected:
    void Show(PenSettings const&) override;
    void Take(PenSettings&) const override;
    void paintEvent(QPaintEvent*) override;

private:
    void Update();
    void ChoosePrograms();

    QComboBox* m_hand;
    QRadioButton* m_pen;
    QRadioButton* m_mouse;
    QSlider* m_speed;
    QComboBox* m_screen;
    QRadioButton* m_all;
    QRadioButton* m_portion;
    QSpinBox* m_sides[4]; // left, top, right, bottom
    QCheckBox* m_proportions;
    QComboBox* m_programs;
    std::vector<std::string> m_with; // programs that the user has chosen
    std::vector<std::string> m_without;
    QList<QWidget*> m_forPen;
};

// Of Windows Vista and 7, where these windows were simpler
class NewPenTab final : public PenTab {
    Q_OBJECT
public:
    NewPenTab();

protected:
    void Show(PenSettings const&) override;
    void Take(PenSettings&) const override;
    void paintEvent(QPaintEvent*) override;

private:
    void Advanced();

    QComboBox* m_upper;
    QComboBox* m_lower;
    QSlider* m_feel;
    QRadioButton* m_pen;
    QRadioButton* m_mouse;
    QCheckBox* m_sound;
    QSlider* m_reach;
    int m_speed { 5 };
    int m_tilt { 0 };
    int m_eraserFeel { PenSettings::s_normalFeel };
};

}
