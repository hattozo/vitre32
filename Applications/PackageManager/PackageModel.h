// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include "Backend.h"

#include <QAbstractTableModel>
#include <QIcon>
#include <QSortFilterProxyModel>

namespace Vitre {

class PackageModel final : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Version, Size, Source, ColumnCount };
    static constexpr int SortRole = Qt::UserRole;

    using QAbstractTableModel::QAbstractTableModel;

    struct Row {
        Package package;
        PackageBackend const* backend { nullptr };
    };
    void Set(QList<Row>);
    void Clear() { Set({}); }
    QList<Row> const& Rows() const { return m_rows; }

    int rowCount(QModelIndex const& parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    int columnCount(QModelIndex const& parent = {}) const override { return parent.isValid() ? 0 : ColumnCount; }
    QVariant data(QModelIndex const&, int role) const override;
    QVariant headerData(int section, Qt::Orientation, int role) const override;

private:
    QIcon IconFor(Package const&) const;

    QList<Row> m_rows;
    mutable QHash<QString, QIcon> m_icons;
};

// Shows those with all words of a text.
class PackageFilter final : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit PackageFilter(PackageModel&, QObject* parent = nullptr);
    void SetText(QString const& text) { Change(text.split(QLatin1Char(' '), Qt::SkipEmptyParts), m_show); }
    enum class Show { Programs, Explicit, Everything };
    void SetShow(Show show) { Change(m_words, show); }

protected:
    bool filterAcceptsRow(int row, QModelIndex const& parent) const override;

private:
    void Change(QStringList words, Show);

    PackageModel& m_model;
    QStringList m_words;
    Show m_show { Show::Everything };
};

}
