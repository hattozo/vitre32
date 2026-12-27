// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QBasicTimer>
#include <QElapsedTimer>
#include <QAbstractButton>
#include <QStringList>

#include <cstdint>
#include <functional>

namespace Vitre {

// What the Calculator of Windows 7 consists of
QPixmap const& CalcPicture(int number);
inline constexpr QColor CalcInk { 30, 57, 91 };

class CalcBack final : public QWidget {
    Q_OBJECT
protected:
    void paintEvent(QPaintEvent*) override;
};

// A picture that other controls stand on
class CalcFrame final : public QWidget {
    Q_OBJECT
public:
    CalcFrame(int picture, QWidget* parent);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    int m_picture;
};

class CalcKey final : public QAbstractButton {
    Q_OBJECT
public:
    enum class Kind { Digit, Function, Memory, Zero, Equals };
    // In the text, _ makes the next letter italic, ^ puts what follows above, | below.
    CalcKey(Kind, QString id, QString const& text, QString shortcuts, QWidget* parent);
    QString const& Id() const { return m_id; }
    QString const& Shortcuts() const { return m_shortcuts; }
    void Press(); // looks pressed for a moment

protected:
    bool event(QEvent*) override;
    void timerEvent(QTimerEvent*) override;
    void paintEvent(QPaintEvent*) override;

private:
    int Picture() const;
    Kind m_kind;
    QString m_id;
    QString m_shortcuts;
    double m_light { 0 }; // how far the pointer has lit it up
    double m_press { 0 }; // what is left of having been pressed
    QElapsedTimer m_time;
    QBasicTimer m_timer;
};

class CalcBits final : public QWidget {
    Q_OBJECT
public:
    explicit CalcBits(QWidget* parent);
    void Set(std::uint64_t value, int bits);

Q_SIGNALS:
    void Toggled(int bit);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    static QRect PlaceOf(int bit);
    std::uint64_t m_value { 0 };
    int m_bits { 64 };
};

struct CalcState {
    QString text;
    QString expression;
    QString count; // of numbers in the list
    QStringList lines;
    bool isError { false };
    bool hasMemory { false };
};

class CalcDisplay final : public QWidget {
    Q_OBJECT
public:
    CalcDisplay(bool isWide, bool isTall, QWidget* parent);
    void Set(CalcState);
    void SetSelected(int);
    CalcBits* bits { nullptr };

Q_SIGNALS:
    void Chosen(int row);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    static constexpr int s_rows = 4;
    void Scroll(int by);
    QRect ArrowPlace(bool isDown) const;
    int Last() const;
    bool m_isTall;
    CalcState m_state;
    int m_first { 0 };
    int m_selected { -1 };
};

// The pane at the right
class CalcPanel : public QWidget {
    Q_OBJECT
public:
    static CalcPanel* Create(int kind, QWidget* parent); // of SevenWindow::Pane

protected:
    using QWidget::QWidget;
    void paintEvent(QPaintEvent*) override;
};

}
