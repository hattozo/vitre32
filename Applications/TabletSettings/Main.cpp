// SPDX-License-Identifier: BSD-2-Clause
#include "PenPages.h"
#include "PenPicture.h"


#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/DrawingTablets.h>
#include <LibVitreWayland/OnlyOne.h>

#include <QApplication>
#include <QFrame>
#include <QLabel>
#include <QPainter>

namespace Vitre {

// The list of tablets above the pages, one beside the other, as drivers have it
class TabletList final : public QWidget {
public:
    TabletList()
        : m_names(FindTablets())
    {
        setFixedHeight(58);
        setAccessibleName(QObject::tr("Tablets"));
        setAccessibleDescription(m_names.join(QStringLiteral(", ")));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(QRect(8, 0, 80, height()), Qt::AlignVCenter, QObject::tr("Tablet:"));
        QRect const list(92, 2, width() - 100, height() - 4);
        painter.fillRect(list, palette().base());
        if (m_names.isEmpty()) {
            painter.setPen(palette().color(QPalette::Disabled, QPalette::Text));
            painter.drawText(list, Qt::AlignCenter, IsPenOnlyMouse() ? QObject::tr("OpenTabletDriver only moves the mouse.\nFor pressure, choose \"Artist Mode\" there.") : QObject::tr("No tablet is connected. These settings are for the next one."));
            return;
        }
        int const each = std::min(150, list.width() / int(m_names.size()));
        for (int i = 0; i < m_names.size(); ++i) {
            QRect const place(list.x() + i * each, list.y(), each, list.height());
            QRect const picture(place.x() + (each - 34) / 2, place.y() + 3, 34, 34);
            painter.drawPixmap(picture.topLeft() + QPoint(1, 1), TabletPicture(32));
            auto const color = QColor(0, 0, 200);
            painter.setPen(QPen(color, 2));
            painter.drawRect(picture);
            painter.setPen(color);
            painter.drawText(QRect(place.x() + 2, picture.bottom() + 2, each - 4, 15), Qt::AlignCenter, fontMetrics().elidedText(m_names[i], Qt::ElideRight, each - 4));
        }
    }

private:
    QStringList m_names;
};

}

int main(int argc, char** argv)
{
    using namespace Vitre;
    QApplication app(argc, argv);
    auto const tr = [](char const* text) { return QCoreApplication::translate("TabletSettings", text); };
    app.setApplicationName(QStringLiteral("Tablet"));
    app.setDesktopFileName(QStringLiteral("org.vitre32.TabletSettings"));
    auto const arguments = app.arguments();
    // Vista has a window of its own for what it does with a pen.
    bool const isPen = XdgPaths::IsSince("Vista") && arguments.value(1) == QLatin1String("pen");
    OnlyOne onlyOne(isPen ? QStringLiteral("PenSettings") : QStringLiteral("TabletSettings"));
    if (!onlyOne.Start())
        return 0;
    if (isPen) {
        UseLetters(Letters::Small);
        SettingsWindow window(XdgPaths::IsSince("7") ? tr("Pen and Touch") : tr("Pen and Input Devices"));
        window.setWindowIcon(QIcon::fromTheme(QStringLiteral("pen-options")));
        window.setFixedSize(370, 446);
        window.AddTab(new PenOptionsTab, tr("Pen Options"), QStringLiteral("options"));
        window.AddTab(new PointerOptionsTab, tr("Pointer Options"), QStringLiteral("pointer"));
        window.AddTab(new FlicksTab, tr("Flicks"), QStringLiteral("flicks"));
        window.OpenTab(arguments.value(2));
        window.show();
        return app.exec();
    }
    SettingsWindow window(tr("Tablet Properties"));
    window.setWindowIcon(TabletPicture(32));
    if (XdgPaths::IsSince("Vista")) {
        UseLetters(Letters::Small);
        window.setFixedSize(490, 400);
        window.AddTab(new MappingTab, tr("Tablet"), QStringLiteral("mapping"));
        window.AddTab(new NewPenTab, tr("Pen"), QStringLiteral("pen"));
    } else {
        window.SetHeader(new TabletList);
        window.setFixedSize(534, 392);
        window.AddTab(new ClassicPenTab(ClassicPenTab::End::Tip), tr("Pen"), QStringLiteral("pen"));
        window.AddTab(new ClassicPenTab(ClassicPenTab::End::Eraser), tr("Eraser"), QStringLiteral("eraser"));
        window.AddTab(new MappingTab, tr("Mapping"), QStringLiteral("mapping"));
    }
    window.OpenTab(arguments.value(1).isEmpty() ? QStringLiteral("pen") : arguments.value(1));
    window.show();
    return app.exec();
}
