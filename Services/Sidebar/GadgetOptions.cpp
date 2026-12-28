// SPDX-License-Identifier: BSD-2-Clause
#include "GadgetOptions.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreWayland/LayerShell.h>

#include <QComboBox>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>

#include <algorithm>
#include <string>
#include <tuple>
#include <utility>

namespace Vitre {

// All as in the original: the parts of the picture of the frame that are not stretched, and
// what is within it
static constexpr QMargins s_frame(19, 18, 23, 24);
static constexpr QMargins s_page(11, 8, 11, 8);
static constexpr int s_title = 41;
static constexpr int s_footer = 48;
static constexpr int s_miniature = 92;
static constexpr int s_above = 14; // that the miniature is higher than the frame

static void DrawNine(QPainter& painter, QRect const& to, QPixmap const& picture, QMargins const& edges)
{
    int const xs[] = { to.left(), to.left() + edges.left(), to.right() + 1 - edges.right(), to.right() + 1 };
    int const ys[] = { to.top(), to.top() + edges.top(), to.bottom() + 1 - edges.bottom(), to.bottom() + 1 };
    int const fromXs[] = { 0, edges.left(), picture.width() - edges.right(), picture.width() };
    int const fromYs[] = { 0, edges.top(), picture.height() - edges.bottom(), picture.height() };
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            QRect const target(QPoint(xs[x], ys[y]), QPoint(xs[x + 1] - 1, ys[y + 1] - 1));
            QRect const source(QPoint(fromXs[x], fromYs[y]), QPoint(fromXs[x + 1] - 1, fromYs[y + 1] - 1));
            if (!target.isEmpty() && !source.isEmpty())
                painter.drawPixmap(target, picture, source);
        }
    }
}

GadgetOptions::GadgetOptions(Gadget& gadget, QString const& name)
    : m_gadget(&gadget)
    , m_options(gadget.MakeOptions())
    , m_name(name)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(name);
    if (!m_options.page)
        m_options.page = new QWidget;
    auto letters = ToQFont({ 12, Qt::black });
    setFont(letters);
    auto* page = m_options.page;
    page->setParent(this);
    page->setFont(letters);
    auto const size = page->size();
    m_inner = QRect(s_frame.left(), s_above + s_frame.top(), size.width() + s_page.left() + s_page.right(), size.height() + s_page.top() + s_page.bottom() + s_title + s_footer);
    page->move(m_inner.topLeft() + QPoint(s_page.left(), s_title + s_page.top()));
    // It reaches a little over the frame.
    setFixedSize(m_inner.right() + 1 + s_frame.right() + 16, m_inner.bottom() + 1 + s_frame.bottom());

    QImage small(gadget.size(), QImage::Format_ARGB32_Premultiplied);
    small.fill(Qt::transparent);
    gadget.render(&small, {}, {}, QWidget::DrawChildren);
    m_miniature = small.width() ? QPixmap::fromImage(small.scaled(s_miniature, std::max(1, small.height() * s_miniature / small.width()), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)) : QPixmap();

    int const y = m_inner.bottom() + 1 - 36;
    auto* ok = new QPushButton(tr("OK"), this);
    ok->setGeometry(m_inner.right() - 166, y, 75, 23);
    auto* cancel = new QPushButton(tr("Cancel"), this);
    cancel->setGeometry(m_inner.right() - 85, y, 75, 23);
    connect(ok, &QPushButton::clicked, this, [this] { Finish(true); });
    connect(cancel, &QPushButton::clicked, this, [this] { Finish(false); });
    connect(&gadget, &QObject::destroyed, this, [this] { Finish(false); });
}

QPoint GadgetOptions::Margins() const { return { s_frame.left(), s_frame.top() + s_above }; }

void GadgetOptions::Finish(bool accept)
{
    if (accept && m_gadget && m_options.accept)
        m_options.accept();
    Q_EMIT Done();
    close();
}

void GadgetOptions::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape)
        Finish(false);
    else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
        Finish(true);
    else
        QWidget::keyPressEvent(event);
}

// Its title moves it. The compositor counts the pointer from where the window was then.
void GadgetOptions::mousePressEvent(QMouseEvent* event) { m_from = event->position().y() < m_inner.y() + s_title ? pos() - screen()->geometry().topLeft() - event->scenePosition().toPoint() : QPoint(); }

void GadgetOptions::mouseMoveEvent(QMouseEvent* event)
{
    if (event->buttons() & Qt::LeftButton && !m_from.isNull())
        PlaceLayerSurface(*this, LayerOptions::Layer::Top, m_from + event->scenePosition().toPoint());
}

void GadgetOptions::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const frame = SidebarPicture("OptionsFrame");
    if (frame.isNull())
        painter.fillRect(m_inner.adjusted(-1, -1, 1, 1), QColor(100, 100, 100));
    else
        DrawNine(painter, m_inner.marginsAdded(s_frame), frame, s_frame);
    painter.fillRect(m_inner, palette().window());
    QRect const title(m_inner.topLeft(), QSize(m_inner.width(), s_title));
    if (auto const band = SidebarPicture("OptionsTitle"); band.isNull())
        painter.fillRect(title, QColor(0x22, 0x2b, 0x32));
    else
        DrawNine(painter, title, band, { 1, 1, 1, 1 });
    DrawLine(painter, title.adjusted(17, 10, -90, 0), Qt::AlignLeft, m_name, { 15, Qt::white });
    int const y = m_inner.bottom() + 1 - s_footer;
    painter.fillRect(m_inner.x(), y, m_inner.width(), 1, QColor(0xd0, 0xd0, 0xd0));
    painter.fillRect(m_inner.x(), y + 1, m_inner.width(), 1, Qt::white);
    if (!m_miniature.isNull())
        painter.drawPixmap(m_inner.right() - 56, m_inner.y() - 30, m_miniature);
}

QLabel* OptionLabel(QWidget* page, QString const& text, QRect const& place)
{
    auto* label = new QLabel(text, page);
    label->setGeometry(place);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    label->setFont(ToQFont({ 12, Qt::black }));
    return label;
}

// Internet Explorer has white ones, unlike all other windows. Those look like a box to type in,
// but a click anywhere opens the list.
class WhiteChoice final : public QComboBox {
public:
    explicit WhiteChoice(QWidget* parent)
        : QComboBox(parent)
    {
        setEditable(true);
        lineEdit()->setReadOnly(true);
        lineEdit()->setFocusPolicy(Qt::NoFocus);
        lineEdit()->setCursor(Qt::ArrowCursor);
        lineEdit()->installEventFilter(this);
        setInsertPolicy(QComboBox::NoInsert);
    }

protected:
    bool eventFilter(QObject* object, QEvent* event) override
    {
        if (object == lineEdit() && lineEdit()->isReadOnly() && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)) {
            setFocus();
            showPopup();
            return true;
        }
        return QComboBox::eventFilter(object, event);
    }
};

QComboBox* OptionChoice(QWidget* page, QStringList const& texts, int current, QRect const& place)
{
    auto* box = new WhiteChoice(page);
    box->addItems(texts);
    box->setCurrentIndex(std::max(0, current));
    box->setGeometry(place);
    box->setFont(ToQFont({ 12, Qt::black }));
    box->setMaxVisibleItems(12);
    return box;
}

PictureChoice::PictureChoice(QWidget* page, QString const& directory, int count, int current, std::function<void(QPainter&, QRect const&, int)> paint, QSize size)
    : QWidget(page)
    , m_directory(directory)
    , m_count(count)
    , m_current(std::clamp(current, 0, count - 1))
    , m_paint(std::move(paint))
{
    setFixedSize(size);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}

// What is below the picture
static constexpr int s_arrows = 33;

QRect PictureChoice::Arrow(bool isNext) const { return { isNext ? width() / 2 + 27 : width() / 2 - 54, height() - s_arrows + 8, 21, 21 }; }

void PictureChoice::Turn(int by)
{
    m_current = (m_current + by + m_count) % m_count;
    update();
}

void PictureChoice::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const picture = [&](char const* name) { return GadgetPicture(m_directory + QStringLiteral("/settings_") + QLatin1String(name) + QStringLiteral(".png")); };
    int const line = height() - s_arrows - 1;
    painter.fillRect(rect().adjusted(1, 1, -1, -1), Qt::white);
    painter.fillRect(QRect(1, line, width() - 2, s_arrows), QColor(0xf0, 0xf0, 0xf0));
    if (picture("box_top").isNull()) {
        painter.setPen(QColor(0xc6, 0xc7, 0xd2));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
        painter.drawLine(0, line, width(), line);
    } else {
        auto const top = picture("box_top");
        auto const bottom = picture("box_bottom");
        auto const left = picture("box_left");
        auto const right = picture("box_right");
        painter.drawTiledPixmap(QRect(0, 0, width(), top.height()), top);
        painter.drawTiledPixmap(QRect(0, height() - bottom.height(), width(), bottom.height()), bottom);
        painter.drawTiledPixmap(QRect(0, 0, left.width(), height()), left);
        painter.drawTiledPixmap(QRect(width() - right.width(), 0, right.width(), height()), right);
        for (auto const& [name, atRight, atBottom] : { std::tuple { "corner_top_left", false, false }, { "corner_top_right", true, false }, { "corner_bottom_left", false, true }, { "corner_bottom_right", true, true } }) {
            auto const corner = picture(name);
            painter.drawPixmap(atRight ? width() - corner.width() : 0, atBottom ? height() - corner.height() : 0, corner);
        }
        auto const divider = picture("divider");
        painter.drawTiledPixmap(QRect(1, line, width() - 2, divider.height()), divider);
    }
    m_paint(painter, QRect(1, 1, width() - 2, line - 1), m_current);
    for (bool const isNext : { false, true }) {
        auto const state = m_pressed == int(isNext) ? "pressed" : m_hot == int(isNext) ? "hover" : "rest";
        auto const arrow = picture((std::string(isNext ? "right_" : "left_") + state).c_str());
        if (arrow.isNull()) {
            painter.setPen(Qt::black);
            painter.drawText(Arrow(isNext), Qt::AlignCenter, isNext ? QStringLiteral(">") : QStringLiteral("<"));
        } else {
            painter.drawPixmap(Arrow(isNext).topLeft(), arrow);
        }
    }
    DrawLine(painter, QRect(width() / 2 - 30, height() - s_arrows + 10, 56, 16), Qt::AlignHCenter, tr("%1 of %2").arg(m_current + 1).arg(m_count), { 12, Qt::black });
}

void PictureChoice::mousePressEvent(QMouseEvent* event)
{
    m_pressed = Arrow(false).contains(event->position().toPoint()) ? 0 : Arrow(true).contains(event->position().toPoint()) ? 1 : -1;
    update();
}

void PictureChoice::mouseReleaseEvent(QMouseEvent* event)
{
    int const pressed = std::exchange(m_pressed, -1);
    if (pressed >= 0 && Arrow(pressed == 1).contains(event->position().toPoint()))
        Turn(pressed == 1 ? 1 : -1);
    update();
}

void PictureChoice::mouseMoveEvent(QMouseEvent* event)
{
    int const hot = Arrow(false).contains(event->position().toPoint()) ? 0 : Arrow(true).contains(event->position().toPoint()) ? 1 : -1;
    if (std::exchange(m_hot, hot) != hot)
        update();
}

void PictureChoice::leaveEvent(QEvent*)
{
    m_hot = -1;
    update();
}

void PictureChoice::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right)
        Turn(event->key() == Qt::Key_Right ? 1 : -1);
    else
        QWidget::keyPressEvent(event);
}

}
