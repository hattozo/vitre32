// SPDX-License-Identifier: BSD-2-Clause
#include "SaveQuestion.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCoreApplication>
#include <QDialog>
#include <QPainter>
#include <QPushButton>

#include <algorithm>

namespace Vitre {

namespace {

// All measures are those of the one in Notepad of Windows Vista.
class SaveDialog final : public QDialog {
public:
    SaveDialog(QWidget* parent, QString const& program, QString const& question)
        : QDialog(parent)
        , m_question(question)
    {
        setWindowTitle(program);
        MarkAsDialog(*this);
        m_font = font();
        m_font.setPixelSize(16);
        static constexpr int widest = 520;
        QFontMetrics const metrics(m_font);
        int const width = std::clamp(metrics.horizontalAdvance(question) + 2 * s_left + 4, 350, widest);
        m_text = metrics.boundingRect(QRect(s_left, 12, width - 2 * s_left, 1000), Qt::TextWordWrap, question);
        m_text.setWidth(width - 2 * s_left);
        m_strip = 12 + std::max(21, m_text.height()) + 28;
        setFixedSize(width, m_strip + 41);

        int right = width - 11;
        auto const add = [&](QString const& text, QMessageBox::StandardButton result) {
            auto* button = new QPushButton(text, this);
            int const wide = std::max(66, fontMetrics().horizontalAdvance(QString(text).remove(QLatin1Char('&'))) + 28);
            button->setGeometry(right - wide, m_strip + 10, wide, 21);
            button->setAutoDefault(true);
            right -= wide + 8;
            connect(button, &QPushButton::clicked, this, [this, result] { done(int(result)); });
            return button;
        };
        auto* cancel = add(tr("Cancel"), QMessageBox::Cancel);
        auto* discard = add(tr("Do&n't Save"), QMessageBox::No);
        auto* save = add(tr("&Save"), QMessageBox::Yes);
        save->setDefault(true);
        save->setFocus();
        setTabOrder(save, discard);
        setTabOrder(discard, cancel);
        setAccessibleName(question);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        auto const& theme = ThemeWatcher::Instance().Current();
        bool const hasSkin = theme.GetSkin();
        QPainter painter(this);
        painter.fillRect(rect(), ToQColor(theme[ColorRole::Window]));
        painter.fillRect(0, m_strip, width(), height() - m_strip, ToQColor(theme[ColorRole::ButtonFace]));
        if (hasSkin)
            painter.fillRect(0, m_strip, width(), 1, QColor(223, 223, 223));
        painter.setFont(m_font);
        painter.setPen(hasSkin ? QColor(0, 51, 153) : ToQColor(theme[ColorRole::WindowText]));
        painter.drawText(m_text, Qt::TextWordWrap, m_question);
    }

private:
    static QString tr(char const* text) { return QCoreApplication::translate("Vitre::SaveDialog", text); }

    static constexpr int s_left = 10;
    QString m_question;
    QFont m_font;
    QRect m_text;
    int m_strip { 0 }; // where the gray part begins
};

}

QMessageBox::StandardButton AskToSave(QWidget* parent, QString const& program, QString const& name, QString const& before)
{
    if (!XdgPaths::IsSince("Vista"))
        return QMessageBox::warning(parent, program, before, QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes);
    SaveDialog dialog(parent, program, QCoreApplication::translate("Vitre::SaveDialog", "Do you want to save changes to %1?").arg(name));
    auto const answer = QMessageBox::StandardButton(dialog.exec());
    return answer == QMessageBox::Yes || answer == QMessageBox::No ? answer : QMessageBox::Cancel;
}

}
