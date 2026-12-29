// SPDX-License-Identifier: BSD-2-Clause
#include "WizardFrame.h"

#include <LibVitreCore/XdgPaths.h>
#include <LibVitreExplorer/VistaBars.h>
#include <LibVitreQtTheme/LanguageTexts.h>
#include <LibVitreQtTheme/QtCanvas.h>
#include <LibVitreQtTheme/ThemeWatcher.h>
#include <LibVitreTheme/GlassFrame.h>
#include <LibVitreTheme/Skin.h>
#include <LibVitreTheme/StylePainter.h>
#include <LibVitreWayland/ShellClient.h>

#include <QCoreApplication>
#include <QIcon>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStackedWidget>

namespace Vitre {

QString BackupText(char const* text) { return QCoreApplication::translate("Vitre::Backup", text); }
static auto const Tr = BackupText;

static constexpr int s_glass = 33;
static constexpr int s_oldHead = 60;
static constexpr int s_foot = 41;

static Theme const& Now() { return ThemeWatcher::Instance().Current(); }
static bool IsNew() { return XdgPaths::IsSince("Vista"); }
static bool HasStyle() { return Now().GetSkin() != nullptr; }
static bool HasGlassNow() { return IsNew() && Now().HasGlass() && CanExtendGlass(); }

namespace {

class BackButton final : public QAbstractButton {
public:
    explicit BackButton(QWidget* parent)
        : QAbstractButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        setAccessibleName(Tr("Back"));
        setShortcut(QKeySequence::Back);
        setGeometry(1, 1, 29, 27);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        static auto const s_colorful = Skin::Load("aero-normalcolor");
        QPainter painter(this);
        QtCanvas canvas(painter);
        auto const* skin = Now().GetSkin() ? Now().GetSkin() : s_colorful.get();
        if (skin && skin->Has("navigation.backbutton")) {
            skin->Draw(canvas, FromQRect(rect()), "navigation.backbutton", !isEnabled() ? 3 : isDown() ? 2 : underMouse() ? 1 : 0);
            return;
        }
        painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::WindowText));
        painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("<"));
    }
};

class LinkButton final : public QAbstractButton {
public:
    LinkButton(QString const& text, QWidget* parent)
        : QAbstractButton(parent)
    {
        setText(text);
        setAccessibleName(text);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        resize(sizeHint());
    }
    QSize sizeHint() const override { return { fontMetrics().horizontalAdvance(text()) + 2, fontMetrics().height() }; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        auto used = font();
        used.setUnderline(true);
        painter.setFont(used);
        painter.setPen(!isEnabled() ? palette().color(QPalette::Disabled, QPalette::WindowText) : !HasStyle() ? ToQColor(Now()[ColorRole::HotTrackingColor]) : underMouse() ? QColor(51, 153, 255) : QColor(0, 102, 204));
        painter.drawText(rect(), Qt::AlignLeft | Qt::AlignTop, text());
        if (hasFocus()) {
            painter.setPen(QPen(palette().color(QPalette::WindowText), 1, Qt::DotLine));
            painter.drawRect(rect().adjusted(0, 0, -1, -1));
        }
    }
};

class Rule final : public QWidget {
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent*) override { QPainter(this).fillRect(0, 0, width(), 1, QColor(204, 204, 204)); }
};

class Box final : public QLabel {
public:
    using QLabel::QLabel;

protected:
    void paintEvent(QPaintEvent* event) override
    {
        if (text().isEmpty())
            return;
        QPainter painter(this);
        painter.setPen(QColor(160, 160, 160));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
        painter.drawPixmap(8, 5, QIcon::fromTheme(QStringLiteral("dialog-warning")).pixmap(16, 16));
        painter.end();
        QLabel::paintEvent(event);
    }
};

}

WizardFrame::WizardFrame(QString const& title, char const* icon, QSize page, QWidget* parent)
    : QDialog(parent)
    , m_pages(new QStackedWidget(this))
    , m_head(IsNew() ? s_glass : s_oldHead)
{
    // The first letter tells the compositor that title and icon are drawn here.
    setWindowTitle(title);
    setWindowIcon(QIcon::fromTheme(QLatin1String(icon), QIcon::fromTheme(QStringLiteral("drive-harddisk"))));
    setFixedSize(page.width(), page.height() + m_head + s_foot);
    if (IsNew()) {
        setAttribute(Qt::WA_TranslucentBackground); // for the glass
        WhenItHasASurface(*this, [this] { SetGlass(*this, GlassKind::Window, QRect(0, 0, 1, s_glass)); });
    }
    m_pages->setGeometry(0, m_head, page.width(), page.height());
    m_back = IsNew() ? static_cast<QAbstractButton*>(new BackButton(this)) : new QPushButton(Tr("< &Back"), this);
    m_next = new QPushButton(this);
    m_next->setDefault(true);
    m_cancel = new QPushButton(this);
    m_cancel->setAutoDefault(false);
    connect(m_back, &QAbstractButton::clicked, this, [this] {
        if (!m_before.isEmpty())
            Show(m_before.takeLast());
    });
    connect(m_next, &QPushButton::clicked, this, [this] { Q_EMIT NextClicked(Current()); });
    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
    SetNext(Tr("&Next"));
    SetCancel(Tr("Cancel"));
    connect(&ThemeWatcher::Instance(), &ThemeWatcher::Changed, this, qOverload<>(&QWidget::update));
}

QWidget* WizardFrame::AddPage(QString const& title)
{
    auto* page = new QWidget;
    page->resize(m_pages->size());
    m_pages->addWidget(page);
    m_titles << title;
    if (IsNew()) {
        auto* label = new QLabel(title, page);
        auto large = label->font();
        large.setPixelSize(16);
        label->setFont(large);
        auto palette = label->palette();
        if (HasStyle())
            palette.setColor(QPalette::WindowText, QColor(0, 51, 153));
        label->setPalette(palette);
        label->setGeometry(38, 19, page->width() - 60, 24);
    }
    return page;
}

int WizardFrame::Current() const { return m_pages->currentIndex(); }

void WizardFrame::Show(int page)
{
    m_pages->setCurrentIndex(page);
    m_back->setEnabled(!m_before.isEmpty());
    SetNext(Tr("&Next"));
    SetCancel(Tr("Cancel"));
    Q_EMIT Entered(page);
    update();
}

void WizardFrame::Go(int page)
{
    m_before << Current();
    Show(page);
}

void WizardFrame::Replace(int page) { Show(page); }

void WizardFrame::SetBackEnabled(bool isEnabled)
{
    if (!isEnabled)
        m_before.clear();
    m_back->setEnabled(isEnabled);
}

void WizardFrame::SetNext(QString const& text, bool isEnabled)
{
    m_next->setText(text);
    m_next->setVisible(!text.isEmpty());
    m_next->setEnabled(isEnabled);
    int const top = height() - s_foot + 9;
    int right = width() - 12;
    if (!m_cancel->isHidden()) {
        int const wide = std::max(66, m_cancel->fontMetrics().horizontalAdvance(m_cancel->text()) + 14);
        m_cancel->setGeometry(right - wide, top, wide, 23);
        right -= wide + 9;
    }
    int const wide = std::max(66, m_next->fontMetrics().horizontalAdvance(text) + 22);
    m_next->setGeometry(right - wide, top, wide, 23);
    if (!IsNew())
        m_back->setGeometry(right - wide - 76, top, 75, 23);
}

void WizardFrame::SetNextEnabled(bool isEnabled) { m_next->setEnabled(isEnabled); }

void WizardFrame::SetCancel(QString const& text)
{
    m_cancel->setText(text);
    m_cancel->setVisible(!text.isEmpty());
    SetNext(m_next->text(), m_next->isEnabled());
}

QLabel* WizardFrame::Text(QWidget* page, QString const& text, int x, int y, int width, bool isGray)
{
    auto* label = new QLabel(text, page);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    if (isGray)
        label->setForegroundRole(QPalette::PlaceholderText);
    label->setGeometry(x, y, width, std::max(label->heightForWidth(width), label->fontMetrics().height()));
    return label;
}

QAbstractButton* WizardFrame::Link(QWidget* page, QString const& text, int x, int y)
{
    auto* link = new LinkButton(text, page);
    link->move(x, y);
    return link;
}

QPushButton* WizardFrame::Button(QWidget* page, QString const& text, int x, int y, int width)
{
    auto* button = new QPushButton(text, page);
    button->setAutoDefault(false);
    button->setGeometry(x, y, width, 23);
    return button;
}

void WizardFrame::Heading(QWidget* page, QString const& text, int x, int y, int width)
{
    auto* label = new QLabel(text, page);
    label->move(x, y);
    label->adjustSize();
    auto* rule = new Rule(page);
    rule->setGeometry(x + label->width() + 14, y + label->height() / 2, width - label->width() - 14, 1);
}

QLabel* WizardFrame::Note(QWidget* page, int x, int y, int width, int height)
{
    auto* note = new Box(page);
    note->setGeometry(x, y, width, height);
    note->setWordWrap(true);
    note->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    note->setContentsMargins(35, 4, 6, 2);
    return note;
}

void WizardFrame::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    auto const& theme = Now();
    QRect const head(0, 0, width(), m_head);
    if (HasGlassNow()) {
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(head, Qt::transparent);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        QtCanvas canvas(painter);
        auto const layout = StylePainter::LayoutWindow(width(), height(), 1, theme, false, false, { true, false });
        painter.save();
        painter.setClipRect(head);
        painter.translate(-layout.content.x, -layout.content.y);
        GlassFrame::DrawBorder(canvas, layout.frame, theme, isActiveWindow() ? WindowState::Active : WindowState::Inactive, false, s_glass);
        painter.restore();
    } else if (IsNew()) {
        painter.fillRect(head, HasStyle() ? ToQColor(theme[isActiveWindow() ? ColorRole::GradientActiveTitle : ColorRole::GradientInactiveTitle]) : palette().color(QPalette::Window));
    }
    auto const white = HasStyle() || !IsNew() ? QColor(Qt::white) : ToQColor(theme[ColorRole::Window]);
    if (IsNew()) {
        painter.drawPixmap(35, 6, windowIcon().pixmap(16, 16));
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(QRect(56, 0, width() - 70, 28), Qt::AlignLeft | Qt::AlignVCenter, windowTitle());
        painter.fillRect(0, m_head, width(), height() - m_head - s_foot, white);
    } else {
        // As wizards were then
        painter.fillRect(rect(), palette().color(QPalette::Window));
        painter.fillRect(head, Qt::white);
        painter.setPen(Qt::black);
        auto bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        if (Current() >= 0)
            painter.drawText(QRect(22, 11, width() - 90, 30), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_titles[Current()]);
        painter.drawPixmap(width() - 46, 14, windowIcon().pixmap(32, 32));
        painter.fillRect(0, m_head - 2, width(), 1, palette().color(QPalette::Mid));
        painter.fillRect(0, m_head - 1, width(), 1, palette().color(QPalette::Light));
        painter.fillRect(0, height() - s_foot, width(), 1, palette().color(QPalette::Mid));
        painter.fillRect(0, height() - s_foot + 1, width(), 1, palette().color(QPalette::Light));
        return;
    }
    QRect const foot(0, height() - s_foot, width(), s_foot);
    painter.fillRect(foot, HasStyle() ? QColor(240, 240, 240) : palette().color(QPalette::Window));
    painter.fillRect(0, foot.y(), width(), 1, QColor(223, 223, 223));
}

}
