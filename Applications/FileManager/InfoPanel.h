// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QStringList>
#include <QWidget>

#include <functional>

class QAbstractButton;

namespace Vitre {

// The page beside the files that Windows 2000 calls a web view: where one is,
// what is selected, and for a disk how full it is.
class InfoPanel final : public QWidget {
    Q_OBJECT
public:
    InfoPanel();

    void SetPlace(QIcon const&, QString const& name);
    // Nothing selected
    void SetHint(QString const&);
    void SetItem(QString const& name, QStringList const& details);
    // A button after some text, and a place that can be opened.
    struct Part {
        enum class Kind { Text, Button, Link } kind { Kind::Text };
        QString text;
        std::function<void()> action {};
    };
    void SetParts(QString const& name, QList<Part> const&);
    void SetDisk(QString const& name, QString const& type, qint64 total, qint64 free);

    // "476 GB": three digits, as Windows shows sizes.
    static QString ThreeDigits(qint64 bytes);

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;

private:
    // Draws a text, unless without a painter, and returns where it ends.
    int Write(QPainter*, QString const&, QFont const&, int y) const;
    void Arrange();

    QIcon m_icon;
    QPixmap m_banner;
    QString m_place;
    QString m_name;
    QList<Part> m_parts;
    QList<QAbstractButton*> m_buttons;
    struct Link {
        QRect area;
        std::function<void()> action;
    };
    QList<Link> m_links;
    qint64 m_total { 0 };
    qint64 m_free { 0 };
};

}
