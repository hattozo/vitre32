// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreShell/Libraries.h>

#include <QAbstractButton>
#include <QFont>
#include <QLabel>

#include <functional>

class QMenu;

namespace Vitre {

// What this bar and the page with all libraries share
namespace LibraryLook {

inline QColor const s_green(0, 110, 18);
inline QColor const s_gray(95, 95, 95);
QFont Sized(QFont, int pixels);
void Tint(QLabel&, QColor const&);
void DrawLine(QPainter&, int y, int width);

}

// "Documents library" above the files, with a link to its folders and how they are
// arranged
class LibraryBar final : public QWidget {
    Q_OBJECT
public:
    static constexpr int Height = 55;
    LibraryBar();
    // `folder` is empty for the library itself, or the name of one within it
    void Set(Library const&, QString const& folder, QString const& arrangement);
    // Fills the menu of "Arrange by"
    std::function<void(QMenu&)> arrange;

Q_SIGNALS:
    void LocationsWanted();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private:
    QLabel* m_title;
    QLabel* m_includes;
    QAbstractButton* m_locations;
    QLabel* m_arrange;
    QAbstractButton* m_order;
};

}
