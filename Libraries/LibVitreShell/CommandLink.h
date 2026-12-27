// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QAbstractButton>
#include <QVariantAnimation>

namespace Vitre {

// A choice with a green arrow, as in the windows of Windows Vista. Below it, there can be
// a text that explains it.
class CommandLink final : public QAbstractButton {
public:
    explicit CommandLink(QString const& text, QWidget* parent, QString const& explanation = {});
    int heightForWidth(int) const override;

protected:
    void paintEvent(QPaintEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void focusInEvent(QFocusEvent*) override;
    void focusOutEvent(QFocusEvent*) override;

private:
    QString m_explanation;
    QVariantAnimation m_glow;
};

}
