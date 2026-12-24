// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QIcon>
#include <QStringList>
#include <QWidget>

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
    void SetDisk(QString const& name, QString const& type, qint64 total, qint64 free);

    // "476 GB": three digits, as Windows shows sizes.
    static QString ThreeDigits(qint64 bytes);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QIcon m_icon;
    QPixmap m_banner;
    QString m_place;
    QString m_name;
    QStringList m_details;
    qint64 m_total { 0 };
    qint64 m_free { 0 };
};

}
