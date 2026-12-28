// SPDX-License-Identifier: BSD-2-Clause
#include "Answers.h"
#include "Gadget.h"

#include <LibVitreShell/Launcher.h>

#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>

namespace Vitre {

namespace {

constexpr int s_row = 20;
constexpr QSize s_list(108, 116);

// Those of the user, as Windows keeps them: a file for each, here in vCards. Other
// programs put them into the second directory.
QStringList Folders() { return { QDir::homePath() + QStringLiteral("/Contacts"), QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/contacts") }; }

QList<Contact> ReadContacts()
{
    static constexpr int mostFiles = 5000;
    static constexpr qint64 largest = 8 * 1024 * 1024;
    QList<Contact> contacts;
    int files = 0;
    for (auto const& folder : Folders()) {
        QDirIterator it(folder, { QStringLiteral("*.vcf"), QStringLiteral("*.vcard") }, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext() && files < mostFiles) {
            QFile file(it.next());
            ++files;
            if (file.size() > largest || !file.open(QIODevice::ReadOnly))
                continue;
            for (auto& contact : ParseCards(file.readAll())) {
                contact.file = file.fileName();
                contacts << contact;
            }
        }
    }
    std::ranges::sort(contacts, [](auto const& a, auto const& b) { return a.Name().localeAwareCompare(b.Name()) < 0; });
    return contacts;
}

class ContactsGadget final : public Gadget {
public:
    explicit ContactsGadget(int number)
        : Gadget(number, { 130, 168 }, { 309, 198 })
        , m_search(new QLineEdit(this))
    {
        setMouseTracking(true);
        m_search->setFrame(false);
        m_search->setAccessibleName(tr("Search"));
        m_search->setFont(ToQFont({ 12, Qt::black }));
        auto palette = m_search->palette();
        palette.setColor(QPalette::Base, Qt::transparent);
        palette.setColor(QPalette::Text, Qt::black);
        m_search->setPalette(palette);
        connect(m_search, &QLineEdit::textChanged, this, [this] {
            m_top = 0;
            m_chosen = 0;
            Filter();
        });
        m_later.setSingleShot(true);
        m_later.setInterval(500);
        connect(&m_later, &QTimer::timeout, this, &ContactsGadget::Look);
        connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_later, qOverload<>(&QTimer::start));
        Resized();
        Look();
    }

    bool CanDragFrom(QPoint point) const override { return !List().contains(point) && !Bar().contains(point) && !Button().contains(point) && (IsLarge() || point.x() > 18); }

    void SetHovered(bool) override
    {
        m_hot = -1;
        update();
    }

protected:
    void Resized() override
    {
        auto const at = Origin() + QPoint(4, 121);
        m_search->setGeometry(at.x(), at.y(), 76, 18);
        m_search->setVisible(IsLarge() || !m_showsDetails);
        update();
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        bool const hasList = IsLarge() || !m_showsDetails;
        painter.drawPixmap(0, 0, Picture(IsLarge() ? "ltr-desk" : m_showsDetails ? "ltr-dock-detail" : "ltr-dock"));
        if (hasList)
            PaintList(painter);
        if ((IsLarge() || m_showsDetails))
            PaintDetails(painter, IsLarge() ? QPoint(165, 25) : QPoint(15, 10));
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        auto const point = event->position().toPoint();
        if (m_isScrolling) {
            ScrollTo(point.y() - m_grip);
            return;
        }
        int const hot = RowAt(point);
        bool const isOnButton = Button().contains(point);
        if (std::exchange(m_hot, hot) != hot || std::exchange(m_isOnButton, isOnButton) != isOnButton)
            update();
        auto const* contact = Current();
        setCursor(contact && !contact->email.isEmpty() && m_mail.contains(point) ? Qt::PointingHandCursor : Qt::ArrowCursor);
        setToolTip(hot >= 0 ? m_shown[hot]->Name() : QString());
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        auto const point = event->position().toPoint();
        m_isPressed = event->button() == Qt::LeftButton;
        if (m_isPressed && (IsLarge() || !m_showsDetails) && Bar().contains(point) && Hidden() > 0) {
            m_isScrolling = true;
            m_grip = Thumb().contains(point) ? point.y() - Thumb().y() : Thumb().height() / 2;
            ScrollTo(point.y() - m_grip);
        }
        update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (!std::exchange(m_isPressed, false) || std::exchange(m_isScrolling, false))
            return;
        auto const point = event->position().toPoint();
        // The tabs at the left
        if (!IsLarge() && QRect(2, 10, 16, 42).contains(point)) {
            ShowDetails(false);
        } else if (!IsLarge() && QRect(2, 54, 16, 31).contains(point)) {
            ShowDetails(true);
        } else if (int const row = RowAt(point); row >= 0) {
            m_chosen = row;
            if (!IsLarge())
                ShowDetails(true);
        } else if (Button().contains(point) && (IsLarge() || !m_showsDetails)) {
            m_search->text().isEmpty() ? m_search->setFocus() : m_search->clear();
        } else if (auto const* contact = Current(); contact && (IsLarge() || m_showsDetails)) {
            if (m_mail.contains(point) && !contact->email.isEmpty()) {
                QUrl url;
                url.setScheme(QStringLiteral("mailto"));
                url.setPath(contact->email);
                QDesktopServices::openUrl(url);
            } else if (m_portrait.contains(point)) {
                m_launcher.OpenFile(QFileInfo(contact->file));
            }
        }
        update();
    }

    void wheelEvent(QWheelEvent* event) override
    {
        m_top = std::clamp(m_top - event->angleDelta().y() / 120 * s_row, 0, std::max(0, Hidden()));
        update();
    }

private:
    static QPixmap Picture(char const* name) { return GadgetPicture(QStringLiteral("Contacts/") + QLatin1String(name) + QStringLiteral(".png")); }
    QPoint Origin() const { return IsLarge() ? QPoint(25, 25) : QPoint(10, 12); }
    QRect List() const { return { Origin(), s_list }; }
    QRect Bar() const { return { Origin() + QPoint(104, 1), QSize(11, 114) }; }
    QRect Button() const { return { Origin() + QPoint(81, 119), QSize(25, 21) }; }
    int Hidden() const { return int(m_shown.size()) * s_row - s_list.height(); }
    QRect Thumb() const
    {
        auto const bar = Bar();
        int const tall = Picture("sbth").height();
        return { bar.x(), bar.y() + (Hidden() > 0 ? m_top * (bar.height() - tall) / Hidden() : 0), bar.width(), tall };
    }
    void ScrollTo(int y)
    {
        auto const bar = Bar();
        int const room = std::max(1, bar.height() - Thumb().height());
        m_top = std::clamp((y - bar.y()) * Hidden() / room, 0, std::max(0, Hidden()));
        update();
    }
    int RowAt(QPoint point) const
    {
        if ((!IsLarge() && m_showsDetails) || !List().contains(point) || (Hidden() > 0 && Bar().contains(point)))
            return -1;
        int const row = (point.y() - Origin().y() + m_top) / s_row;
        return row < m_shown.size() ? row : -1;
    }
    Contact const* Current() const { return m_chosen < m_shown.size() ? m_shown[m_chosen] : nullptr; }

    void ShowDetails(bool isWanted)
    {
        m_showsDetails = isWanted;
        m_search->setVisible(!isWanted);
        update();
    }

    void PaintList(QPainter& painter)
    {
        auto const at = Origin();
        auto const wanted = m_search->text().trimmed();
        if (m_shown.isEmpty()) {
            painter.setFont(ToQFont({ 12, Qt::black }));
            painter.setPen(Qt::black);
            painter.drawText(QRect(at.x() + 7, at.y() + 53, 105, 48), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, tr("No items match your search."));
        }
        painter.save();
        painter.setClipRect(List());
        for (int i = m_top / s_row; i < m_shown.size() && i * s_row - m_top < s_list.height(); ++i) {
            QRect const row(at.x(), at.y() + i * s_row - m_top, 102, s_row);
            // Every second one is darker.
            if (i % 2 == 0)
                painter.fillRect(row, QColor(0xd6, 0xe0, 0xfd));
            if (i == m_hot)
                painter.drawPixmap(row, Picture("box"));
            auto const name = m_shown[i]->Name();
            auto const text = row.adjusted(2, 2, -2, 0);
            if (auto const found = wanted.isEmpty() ? -1 : name.indexOf(wanted, 0, Qt::CaseInsensitive); found >= 0) {
                QFontMetrics const metrics(ToQFont({ 12, Qt::black }));
                painter.fillRect(text.x() + metrics.horizontalAdvance(name.left(found)), text.y(), metrics.horizontalAdvance(name.mid(found, wanted.size())), 16, QColor(0x99, 0xb0, 0xdd));
            }
            DrawLine(painter, text, Qt::AlignLeft, name, { 12, Qt::black, IsLarge() && i == m_chosen });
        }
        painter.restore();
        painter.setOpacity(0.5);
        painter.drawTiledPixmap(Bar(), Picture("sbbg"));
        painter.drawPixmap(Thumb().topLeft(), Picture("sbth"));
        painter.setOpacity(1);
        painter.drawPixmap(at + QPoint(1, 117), Picture("searchbox"));
        if (m_search->text().isEmpty() && !m_search->hasFocus())
            DrawLine(painter, QRect(at + QPoint(5, 120), QSize(70, 16)), Qt::AlignLeft, tr("Search"), { 12, QColor(128, 128, 128), false, nullptr, true });
        auto const* state = !m_isOnButton ? "rest" : m_isPressed ? "pressed" : "hover";
        painter.drawPixmap(Button().topLeft(), Picture((std::string(m_search->text().isEmpty() ? "ltr-stocks_search_" : "ltr-stocks_clear_") + state).c_str()));
    }

    void PaintDetails(QPainter& painter, QPoint at)
    {
        static constexpr QColor gray(0x83, 0x89, 0x9a);
        auto const* contact = Current();
        painter.drawPixmap(at + QPoint(1, 4), Picture("tile"));
        m_portrait = QRect(at + QPoint(4, 7), QSize(21, 21)); // within its frame
        QPixmap portrait;
        if (contact && !contact->picture.isEmpty() && portrait.loadFromData(contact->picture))
            painter.drawPixmap(m_portrait, portrait.scaled(m_portrait.size(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
        painter.fillRect(at.x(), at.y() + 38, 100, 1, QColor(0xa0, 0xa0, 0xa0));
        DrawLine(painter, QRect(at + QPoint(0, 39), QSize(105, 15)), Qt::AlignLeft, tr("Email:"), { 11, gray, true });
        DrawLine(painter, QRect(at + QPoint(0, 74), QSize(105, 15)), Qt::AlignLeft, tr("Phone:"), { 11, gray, true });
        m_mail = {};
        if (!contact)
            return;
        DrawLine(painter, QRect(at + QPoint(42, 5), QSize(70, 16)), Qt::AlignLeft, contact->first, { 12, Qt::black, true });
        DrawLine(painter, QRect(at + QPoint(42, 19), QSize(70, 15)), Qt::AlignLeft, contact->last, { 11, Qt::black, true });
        m_mail = QRect(at + QPoint(0, 54), QSize(105, 15));
        DrawLine(painter, m_mail, Qt::AlignLeft, contact->email, { 11, QColor(0, 0x66, 0xcc) });
        for (int i = 0; i < contact->phones.size(); ++i) {
            auto const& [kind, number] = contact->phones[i];
            painter.drawPixmap(at + QPoint(0, 90 + i * 16), Picture((kind.toStdString() + "Phone").c_str()));
            DrawLine(painter, QRect(at + QPoint(18, 89 + i * 16), QSize(92, 15)), Qt::AlignLeft, number, { 11, Qt::black });
        }
    }

    void Filter()
    {
        auto const wanted = m_search->text().trimmed();
        m_shown.clear();
        for (auto const& contact : std::as_const(m_contacts)) {
            if (contact.Name().contains(wanted, Qt::CaseInsensitive))
                m_shown << &contact;
        }
        m_top = std::clamp(m_top, 0, std::max(0, Hidden()));
        update();
    }

    void Look()
    {
        for (auto const& folder : Folders()) {
            if (QFileInfo(folder).isDir() && !m_watcher.directories().contains(folder))
                m_watcher.addPath(folder);
        }
        QThreadPool::globalInstance()->start([self = QPointer<ContactsGadget>(this)] {
            auto contacts = ReadContacts();
            QMetaObject::invokeMethod(qApp, [self, contacts = std::move(contacts)]() mutable {
                if (!self)
                    return;
                self->m_shown.clear();
                self->m_contacts = std::move(contacts);
                self->Filter();
            });
        });
    }

    QLineEdit* m_search;
    QFileSystemWatcher m_watcher;
    QTimer m_later;
    Launcher m_launcher;
    QList<Contact> m_contacts;
    QList<Contact const*> m_shown;
    qsizetype m_chosen { 0 };
    int m_top { 0 }; // how far the list is scrolled
    int m_hot { -1 };
    int m_grip { 0 };
    bool m_showsDetails { false };
    bool m_isPressed { false };
    bool m_isScrolling { false };
    bool m_isOnButton { false };
    QRect m_mail;
    QRect m_portrait;
};

}

Gadget* MakeContactsGadget(int number) { return new ContactsGadget(number); }

}
