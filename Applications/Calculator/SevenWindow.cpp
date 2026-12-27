// SPDX-License-Identifier: BSD-2-Clause
#include "SevenWindow.h"

#include "SevenParts.h"

#include <LibVitreCore/ConfigFile.h>
#include <LibVitreCore/XdgPaths.h>
#include <LibVitreShell/HelpMenu.h>

#include <QPointer>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QLocale>
#include <QMenuBar>
#include <QRadioButton>
#include <QTimer>

#include <cmath>

namespace Vitre {

// Measured in the real one. Everything stands on a grid.
static constexpr int s_margin = 11;
static constexpr int s_step = 39;
static constexpr int s_rowStep = 32;
static constexpr int s_panelWidth = 376;
static constexpr int s_digits = 16;

static constexpr Number s_pi = 3.14159265358979323846264L;

bool SevenWindow::IsPossible() { return !CalcPicture(157).isNull(); }

SevenWindow::SevenWindow()
    : m_real(ComputeReal)
    , m_integers([this](std::int64_t a, Binary operation, std::int64_t b) { return ComputeWhole(a, operation, b, m_bits); })
{
    setWindowTitle(tr("Calculator"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("accessories-calculator")));
    auto const settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    m_mode = Mode(std::clamp(settings.GetInt("Calculator", "Mode").value_or(0), 0, 3));
    m_hasHistory = settings.GetBool("Calculator", "History").value_or(false);
    m_isGrouped = settings.GetBool("Calculator", "DigitGrouping").value_or(false);
    AddMenus();
    Build();
}

void SevenWindow::Remember(char const* key, std::string const& value)
{
    auto settings = ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {});
    settings.Set("Calculator", key, value);
    settings.Save(XdgPaths::SettingsFile());
}

void SevenWindow::AddMenus()
{
    auto* view = menuBar()->addMenu(tr("&View"));
    m_modes = new QActionGroup(this);
    for (auto const& [name, mode, key] : { std::tuple { tr("S&tandard"), Mode::Standard, Qt::Key_1 }, { tr("&Scientific"), Mode::Scientific, Qt::Key_2 }, { tr("&Programmer"), Mode::Programmer, Qt::Key_3 }, { tr("St&atistics"), Mode::Statistics, Qt::Key_4 } }) {
        auto* action = view->addAction(name, QKeySequence(Qt::ALT | key), this, [this, mode] { SetMode(mode); });
        action->setCheckable(true);
        action->setChecked(mode == m_mode);
        m_modes->addAction(action);
    }
    view->addSeparator();
    auto* history = view->addAction(tr("Histor&y"), QKeySequence(Qt::CTRL | Qt::Key_H), this, [this](bool isOn) {
        m_hasHistory = isOn;
        Remember("History", isOn ? "true" : "false");
        Build();
    });
    history->setCheckable(true);
    history->setChecked(m_hasHistory);
    auto* grouping = view->addAction(tr("D&igit grouping"), this, [this](bool isOn) {
        m_isGrouped = isOn;
        Remember("DigitGrouping", isOn ? "true" : "false");
        Update();
    });
    grouping->setCheckable(true);
    grouping->setChecked(m_isGrouped);
    view->addSeparator();
    m_panes = new QActionGroup(this);
    auto const pane = [this](QMenu* menu, QString const& name, QKeySequence const& key, Pane which) {
        auto* action = menu->addAction(name, key, this, [this, which] { SetPane(which); });
        action->setCheckable(true);
        action->setChecked(which == m_pane);
        m_panes->addAction(action);
    };
    pane(view, tr("&Basic"), QKeySequence(Qt::CTRL | Qt::Key_F4), Pane::None);
    pane(view, tr("&Unit conversion"), QKeySequence(Qt::CTRL | Qt::Key_U), Pane::Units);
    pane(view, tr("&Date calculation"), QKeySequence(Qt::CTRL | Qt::Key_E), Pane::Dates);
    auto* sheets = view->addMenu(tr("&Worksheets"));
    pane(sheets, tr("&Mortgage"), {}, Pane::Mortgage);
    pane(sheets, tr("&Vehicle lease"), {}, Pane::Lease);
    pane(sheets, tr("&Fuel economy (mpg)"), {}, Pane::FuelMiles);
    pane(sheets, tr("F&uel economy (L/100 km)"), {}, Pane::FuelLiters);

    auto* edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(tr("&Copy"), QKeySequence::Copy, this, [this] { QApplication::clipboard()->setText(IsProgrammer() ? QString::fromStdString(InBase(Whole(), m_base, m_bits)) : m_typed.isEmpty() ? Format(m_value).remove(QLocale().groupSeparator()) : m_typed); });
    edit->addAction(tr("&Paste"), QKeySequence::Paste, this, &SevenWindow::Paste);
    edit->addSeparator();
    m_historyMenu = edit->addMenu(tr("&History"));
    m_historyMenu->addAction(tr("Copy h&istory"), this, [this] {
        QStringList lines;
        if (m_mode == Mode::Statistics) {
            for (auto const value : m_list)
                lines << Format(value);
        } else {
            for (auto const& step : m_history)
                lines << step.expression + QStringLiteral(" = ") + step.result;
        }
        QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
    });
    m_historyMenu->addAction(tr("C&lear"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D), this, [this] {
        m_history.clear();
        m_list.clear();
        Update();
    });
    AddHelpMenu(*this, tr("Calculator"));
}

void SevenWindow::SetMode(Mode mode)
{
    if (mode == m_mode)
        return;
    // The number goes along.
    auto const value = IsProgrammer() ? Number(Whole()) : Value();
    ClearAll();
    m_mode = mode;
    m_isOtherMode = true;
    if (IsProgrammer()) {
        m_base = 10;
        m_whole = std::abs(value) < 9.2e18L ? FitInto(std::int64_t(value), m_bits) : 0;
    } else {
        m_value = value;
    }
    Remember("Mode", std::to_string(int(mode)));
    Build();
}

void SevenWindow::SetPane(Pane pane)
{
    m_pane = pane;
    Build();
}

CalcKey* SevenWindow::AddKey(QString const& id, QString const& text, int column, int row, std::function<void()> act, QString const& shortcuts, int wide, int high)
{
    auto const kind = id.startsWith(QLatin1Char('M')) && id.size() == 2 ? CalcKey::Kind::Memory
        : high > 1                                                      ? CalcKey::Kind::Equals
        : wide > 1                                                      ? CalcKey::Kind::Zero
        : id == QLatin1String(".") || (id.size() == 1 && id[0].isDigit()) ? CalcKey::Kind::Digit
                                                                        : CalcKey::Kind::Function;
    auto* key = new CalcKey(kind, id, text, shortcuts, m_center);
    key->move(s_margin + column * s_step, row);
    connect(key, &QAbstractButton::clicked, this, [this, act = std::move(act)] {
        act();
        Update();
    });
    m_keys << key;
    return key;
}

void SevenWindow::Build()
{
    m_keys.clear();
    m_display = nullptr;
    m_panel = nullptr;
    auto* center = new CalcBack;
    m_center = center;
    bool const isWide = m_mode == Mode::Scientific || IsProgrammer();
    bool const isTall = m_mode == Mode::Statistics || (m_hasHistory && !IsProgrammer());
    int const width = isWide ? 408 : 213;
    m_display = new CalcDisplay(isWide, isTall, center);
    m_display->move(s_margin, s_margin);
    connect(m_display, &CalcDisplay::Chosen, this, [this](int row) {
        // Its result can be used again.
        if (m_mode == Mode::Statistics) {
            m_display->SetSelected(row);
        } else if (row < int(m_history.size())) {
            m_display->SetSelected(row);
            bool isGood = false;
            if (auto const value = QLocale().toDouble(m_history[std::size_t(row)].result, &isGood); isGood) {
                m_error.clear();
                Show(value);
                Update();
            }
        }
    });

    int top = s_margin + m_display->height() + 5;
    if (IsProgrammer()) {
        auto* bits = new CalcBits(center);
        bits->move(s_margin, top);
        connect(bits, &CalcBits::Toggled, this, &SevenWindow::ToggleBit);
        m_display->bits = bits;
        top += 66;
    }
    // From there on, rows. That of the memory stands apart where numbers are listed.
    auto const row = [&](int number) { return top + number * s_rowStep + (m_mode == Mode::Statistics && number > 0 ? (number == 1 ? 1 : 0) : 0); };
    int const right = isWide ? 5 : 0; // the column where the simple calculator begins
    for (int i = 0; auto const name : QStringLiteral("CRS+-")) {
        AddKey(QStringLiteral("M") + name, QStringLiteral("M") + name, right + i, row(0), [this, name] { Memory(name); }, {});
        ++i;
    }
    auto const digit = [&](int number, int column, int line) { AddKey(QString::number(number), QString::number(number), column, row(line), [this, number] { Digit(QChar(u'0' + number)); }, QString::number(number)); };
    for (int number = 1; number <= 9; ++number)
        digit(number, right + (number - 1) % 3, 4 - (number - 1) / 3);
    AddKey(QStringLiteral("0"), QStringLiteral("0"), right, row(5), [this] { Digit(u'0'); }, QStringLiteral("0"), 2);
    AddKey(QStringLiteral("."), QLocale().decimalPoint(), right + 2, row(5), [this] { Point(); }, QStringLiteral(".,"));
    AddKey(QStringLiteral("back"), QStringLiteral("\u2190"), right, row(1), [this] { Backspace(); }, QStringLiteral("\b"));

    auto const operation = [&](QString const& id, QString const& text, int column, int line, Binary what, QString const& keys, QString const& sign = {}) {
        AddKey(id, text, column, row(line), [this, what, sign = sign.isEmpty() ? text : sign] { Operate(what, sign); }, keys);
    };
    auto const function = [&](QString const& id, QString const& text, int column, int line, std::function<std::optional<Number>(Number)> compute, QString const& name = {}, QString const& keys = {}) {
        AddKey(id, text, column, row(line), [this, compute = std::move(compute), name = name.isEmpty() ? text : name] { Apply(name, compute); }, keys);
    };

    if (m_mode == Mode::Statistics) {
        AddKey(QStringLiteral("CAD"), QStringLiteral("CAD"), 1, row(1), [this] { m_list.clear(); ClearAll(); });
        AddKey(QStringLiteral("C"), QStringLiteral("C"), 2, row(1), [this] { ClearAll(); }, QStringLiteral("\x1b\x7f"));
        AddKey(QStringLiteral("F-E"), QStringLiteral("F-E"), 3, row(1), [this] { m_isExponential = !m_isExponential; });
        AddKey(QStringLiteral("Exp"), QStringLiteral("Exp"), 4, row(1), [this] { Digit(u'e'); }, QStringLiteral("x"));
        auto const value = [&](QString const& id, QString const& text, int column, int line, auto pick) {
            AddKey(id, text, column, row(line), [this, pick] { StatisticsKey(pick(Summarize(m_list))); });
        };
        value(QStringLiteral("mean"), QStringLiteral("_x\u0304"), 3, 2, [](Statistics const& all) { return all.Mean(); });
        value(QStringLiteral("mean2"), QStringLiteral("_x\u0304^2"), 4, 2, [](Statistics const& all) { return all.MeanOfSquares(); });
        value(QStringLiteral("sum"), QStringLiteral("\u2211_x"), 3, 3, [](Statistics const& all) { return std::optional(all.sum); });
        value(QStringLiteral("sum2"), QStringLiteral("\u2211_x^2"), 4, 3, [](Statistics const& all) { return std::optional(all.squares); });
        value(QStringLiteral("sn"), QStringLiteral("_\u03c3|n"), 3, 4, [](Statistics const& all) { return all.Deviation(false); });
        value(QStringLiteral("sn1"), QStringLiteral("_\u03c3|n-1"), 4, 4, [](Statistics const& all) { return all.Deviation(true); });
        AddKey(QStringLiteral("neg"), QStringLiteral("\u00b1"), 3, row(5), [this] { Negate(); });
        AddKey(QStringLiteral("Add"), tr("Add"), 4, row(5), [this] { AddToList(); }, QStringLiteral("\r\n"));
    } else {
        AddKey(QStringLiteral("CE"), QStringLiteral("CE"), right + 1, row(1), [this] { ClearEntry(); }, QStringLiteral("\x7f"));
        AddKey(QStringLiteral("C"), QStringLiteral("C"), right + 2, row(1), [this] { ClearAll(); }, QStringLiteral("\x1b"));
        AddKey(QStringLiteral("neg"), QStringLiteral("\u00b1"), right + 3, row(1), [this] { Negate(); });
        function(QStringLiteral("sqrt"), QStringLiteral("\u221a"), right + 4, 1, [](Number x) { return std::optional(std::sqrtl(x)); }, QStringLiteral("sqrt"), QStringLiteral("@"));
        operation(QStringLiteral("/"), QStringLiteral("/"), right + 3, 2, Binary::Divide, QStringLiteral("/"));
        operation(QStringLiteral("*"), QStringLiteral("*"), right + 3, 3, Binary::Multiply, QStringLiteral("*"));
        operation(QStringLiteral("-"), QStringLiteral("-"), right + 3, 4, Binary::Subtract, QStringLiteral("-"));
        operation(QStringLiteral("+"), QStringLiteral("+"), right + 3, 5, Binary::Add, QStringLiteral("+"));
        AddKey(QStringLiteral("%"), QStringLiteral("%"), right + 4, row(2), [this] { Percent(); }, m_mode == Mode::Standard ? QStringLiteral("%") : QString());
        function(QStringLiteral("1/x"), QStringLiteral("1/_x"), right + 4, 3, [](Number x) { return x == 0 ? std::nullopt : std::optional(1 / x); }, QStringLiteral("reciproc"), IsProgrammer() ? QString() : QStringLiteral("r"));
        AddKey(QStringLiteral("="), QStringLiteral("="), right + 4, row(4), [this] { Equals(); }, QStringLiteral("=\r\n"), 1, 2);
    }

    auto const radio = [this](CalcFrame* frame, QString const& text, QPoint at, bool isOn, std::function<void()> act) {
        auto* button = new QRadioButton(text, frame);
        button->setFocusPolicy(Qt::NoFocus);
        auto palette = button->palette();
        palette.setColor(QPalette::WindowText, CalcInk);
        button->setPalette(palette);
        button->move(at);
        button->adjustSize();
        button->setChecked(isOn);
        connect(button, &QRadioButton::clicked, this, [this, act = std::move(act)] {
            act();
            Update();
        });
    };
    if (m_mode == Mode::Scientific) {
        auto* angles = new CalcFrame(3104, center);
        angles->move(s_margin, row(0));
        radio(angles, tr("Degrees"), { 7, 3 }, m_angle == 0, [this] { m_angle = 0; });
        radio(angles, tr("Radians"), { 71, 3 }, m_angle == 1, [this] { m_angle = 1; });
        radio(angles, tr("Grads"), { 138, 3 }, m_angle == 2, [this] { m_angle = 2; });
        auto* empty = new CalcFrame(3105, center);
        empty->move(s_margin, row(1));
        auto const toAngle = [this](Number x) { return m_angle == 0 ? x * s_pi / 180 : m_angle == 2 ? x * s_pi / 200 : x; };
        auto const fromAngle = [this](Number x) { return m_angle == 0 ? x * 180 / s_pi : m_angle == 2 ? x * 200 / s_pi : x; };
        // So that the sine of 180 degrees is nothing.
        auto const tidy = [](Number x) { return std::abs(x) < 1e-17L ? Number(0) : x; };
        using F = std::function<std::optional<Number>(Number)>;
        auto const angle = [&](QString const& id, int column, int line, F direct, F inverse, QString const& keys = {}) {
            if (m_isInverse)
                function(id, id + QStringLiteral("^-1"), column, line, [inverse, fromAngle](Number x) -> std::optional<Number> { auto const result = inverse(x); return result ? std::optional(fromAngle(*result)) : result; }, QStringLiteral("a") + id, keys);
            else
                function(id, id, column, line, [direct, toAngle](Number x) { return direct(toAngle(x)); }, id, keys);
        };
        auto const both = [&](QString const& id, QString const& text, QString const& other, int column, int line, F direct, F inverse, QString const& name, QString const& otherName, QString const& keys = {}) {
            function(id, m_isInverse ? other : text, column, line, m_isInverse ? inverse : direct, m_isInverse ? otherName : name, keys);
        };
        auto* inverse = AddKey(QStringLiteral("Inv"), tr("Inv"), 1, row(1), [this] {
            m_isInverse = !m_isInverse;
            QTimer::singleShot(0, this, [this] { Build(); }); // The key itself goes, too.
        });
        inverse->setCheckable(true);
        inverse->setChecked(m_isInverse);
        both(QStringLiteral("ln"), QStringLiteral("ln"), QStringLiteral("e^x"), 2, 1, [](Number x) { return std::optional(std::logl(x)); }, [](Number x) { return std::optional(std::expl(x)); }, QStringLiteral("ln"), QStringLiteral("powe"), QStringLiteral("n"));
        AddKey(QStringLiteral("("), QStringLiteral("("), 3, row(1), [this] { Open(); }, QStringLiteral("("));
        AddKey(QStringLiteral(")"), QStringLiteral(")"), 4, row(1), [this] { Close(); }, QStringLiteral(")"));
        both(QStringLiteral("Int"), QStringLiteral("Int"), QStringLiteral("Frac"), 0, 2, [](Number x) { return std::optional(std::truncl(x)); }, [](Number x) { return std::optional(x - std::truncl(x)); }, QStringLiteral("Int"), QStringLiteral("frac"), QStringLiteral(";"));
        // Without the angle, unlike the others
        auto const hyperbolic = [&](QString const& id, int line, F direct, F inverseOne) { both(id, id, id + QStringLiteral("^-1"), 1, line, direct, inverseOne, id, QStringLiteral("a") + id); };
        hyperbolic(QStringLiteral("sinh"), 2, [](Number x) { return std::optional(std::sinhl(x)); }, [](Number x) { return std::optional(std::asinhl(x)); });
        hyperbolic(QStringLiteral("cosh"), 3, [](Number x) { return std::optional(std::coshl(x)); }, [](Number x) { return std::optional(std::acoshl(x)); });
        hyperbolic(QStringLiteral("tanh"), 4, [](Number x) { return std::optional(std::tanhl(x)); }, [](Number x) { return std::optional(std::atanhl(x)); });
        angle(QStringLiteral("sin"), 2, 2, [tidy](Number x) { return std::optional(tidy(std::sinl(x))); }, [](Number x) { return std::optional(std::asinl(x)); }, QStringLiteral("s"));
        angle(QStringLiteral("cos"), 2, 3, [tidy](Number x) { return std::optional(tidy(std::cosl(x))); }, [](Number x) { return std::optional(std::acosl(x)); }, QStringLiteral("o"));
        angle(QStringLiteral("tan"), 2, 4, [tidy](Number x) -> std::optional<Number> { return tidy(std::cosl(x)) == 0 ? std::nullopt : std::optional(tidy(std::tanl(x))); }, [](Number x) { return std::optional(std::atanl(x)); }, QStringLiteral("t"));
        function(QStringLiteral("x2"), QStringLiteral("_x^2"), 3, 2, [](Number x) { return std::optional(x * x); }, QStringLiteral("sqr"), QStringLiteral("q"));
        function(QStringLiteral("n!"), QStringLiteral("n!"), 4, 2, [](Number x) -> std::optional<Number> { return x < 0 || x > 1754 ? std::nullopt : std::optional(x == std::floor(x) ? std::roundl(std::tgammal(x + 1)) : std::tgammal(x + 1)); }, QStringLiteral("fact"), QStringLiteral("!"));
        // Degrees with minutes and seconds behind the point, and back
        both(QStringLiteral("dms"), QStringLiteral("dms"), QStringLiteral("deg"), 0, 3,
            [](Number x) {
                auto const whole = std::truncl(x);
                auto const minutes = (x - whole) * 60;
                auto const m = std::truncl(minutes + std::copysignl(1e-12L, x));
                return std::optional(whole + m / 100 + (minutes - m) * 60 / 10000);
            },
            [](Number x) {
                auto const whole = std::truncl(x);
                auto const rest = (x - whole) * 100;
                auto const m = std::truncl(rest + std::copysignl(1e-12L, x));
                return std::optional(whole + m / 60 + (rest - m) * 100 / 3600);
            },
            QStringLiteral("dms"), QStringLiteral("degrees"), QStringLiteral("m"));
        operation(QStringLiteral("xy"), QStringLiteral("_x^_y"), 3, 3, Binary::Power, QStringLiteral("y^"), QStringLiteral("^"));
        operation(QStringLiteral("yrootx"), QStringLiteral("^_y\u221a_x"), 4, 3, Binary::Root, {}, QStringLiteral("yroot"));
        AddKey(QStringLiteral("pi"), m_isInverse ? QStringLiteral("2*\u03c0") : QStringLiteral("\u03c0"), 0, row(4), [this] { Show(m_isInverse ? 2 * s_pi : s_pi); }, QStringLiteral("p"));
        function(QStringLiteral("x3"), QStringLiteral("_x^3"), 3, 4, [](Number x) { return std::optional(x * x * x); }, QStringLiteral("cube"), QStringLiteral("#"));
        function(QStringLiteral("cuberoot"), QStringLiteral("^3\u221a_x"), 4, 4, [](Number x) { return std::optional(std::cbrtl(x)); }, QStringLiteral("cuberoot"));
        auto* exponential = AddKey(QStringLiteral("F-E"), QStringLiteral("F-E"), 0, row(5), [this] { m_isExponential = !m_isExponential; }, QStringLiteral("v"));
        exponential->setCheckable(true);
        exponential->setChecked(m_isExponential);
        AddKey(QStringLiteral("Exp"), QStringLiteral("Exp"), 1, row(5), [this] { Digit(u'e'); }, QStringLiteral("x"));
        operation(QStringLiteral("Mod"), QStringLiteral("Mod"), 2, 5, Binary::Modulo, QStringLiteral("d%"));
        function(QStringLiteral("log"), QStringLiteral("log"), 3, 5, [](Number x) { return std::optional(std::log10l(x)); }, QStringLiteral("log"), QStringLiteral("l"));
        function(QStringLiteral("10x"), QStringLiteral("10^x"), 4, 5, [](Number x) { return std::optional(std::powl(10, x)); }, QStringLiteral("powten"));
    }
    if (IsProgrammer()) {
        auto* bases = new CalcFrame(3103, center);
        bases->move(s_margin, row(0));
        auto* sizes = new CalcFrame(3103, center);
        sizes->move(s_margin, row(3));
        for (int i = 0; auto const& [name, base] : { std::pair { tr("Hex"), 16 }, { tr("Dec"), 10 }, { tr("Oct"), 8 }, { tr("Bin"), 2 } }) {
            radio(bases, name, { 7, 5 + i++ * 20 }, base == m_base, [this, base] {
                m_whole = Whole();
                m_typed.clear();
                m_isNew = true;
                m_base = base;
            });
        }
        for (int i = 0; auto const& [name, bits] : { std::pair { tr("Qword"), 64 }, { tr("Dword"), 32 }, { tr("Word"), 16 }, { tr("Byte"), 8 } }) {
            radio(sizes, name, { 7, 5 + i++ * 20 }, bits == m_bits, [this, bits] {
                m_whole = FitInto(Whole(), bits);
                m_typed.clear();
                m_isNew = true;
                m_bits = bits;
            });
        }
        auto* empty = new CalcFrame(3105, center);
        empty->move(s_margin + 2 * s_step, row(0));
        operation(QStringLiteral("Mod"), QStringLiteral("Mod"), 3, 0, Binary::Modulo, QStringLiteral("%"));
        AddKey(QStringLiteral("("), QStringLiteral("("), 2, row(1), [this] { Open(); }, QStringLiteral("("));
        AddKey(QStringLiteral(")"), QStringLiteral(")"), 3, row(1), [this] { Close(); }, QStringLiteral(")"));
        AddKey(QStringLiteral("RoL"), QStringLiteral("RoL"), 2, row(2), [this] { ApplyWhole(QStringLiteral("RoL"), [this](std::int64_t x) { return Rotate(x, m_bits, true); }); }, QStringLiteral("j"));
        AddKey(QStringLiteral("RoR"), QStringLiteral("RoR"), 3, row(2), [this] { ApplyWhole(QStringLiteral("RoR"), [this](std::int64_t x) { return Rotate(x, m_bits, false); }); }, QStringLiteral("k"));
        operation(QStringLiteral("Or"), QStringLiteral("Or"), 2, 3, Binary::Or, QStringLiteral("|"));
        operation(QStringLiteral("Xor"), QStringLiteral("Xor"), 3, 3, Binary::Xor, QStringLiteral("^"));
        operation(QStringLiteral("Lsh"), QStringLiteral("Lsh"), 2, 4, Binary::ShiftLeft, QStringLiteral("<"));
        operation(QStringLiteral("Rsh"), QStringLiteral("Rsh"), 3, 4, Binary::ShiftRight, QStringLiteral(">"));
        AddKey(QStringLiteral("Not"), QStringLiteral("Not"), 2, row(5), [this] { ApplyWhole(QStringLiteral("Not"), [](std::int64_t x) { return ~x; }); }, QStringLiteral("~"));
        operation(QStringLiteral("And"), QStringLiteral("And"), 3, 5, Binary::And, QStringLiteral("&"));
        for (int i = 0; auto const letter : QStringLiteral("ABCDEF")) {
            AddKey(QStringLiteral("hex") + letter, letter, 4, row(i), [this, letter] { Digit(letter); }, letter.toLower());
            ++i;
        }
    }

    int const height = top + 5 * s_rowStep + 27 + 12;
    if (m_pane != Pane::None) {
        m_panel = CalcPanel::Create(int(m_pane), center);
        m_panel->setGeometry(width, s_margin, s_panelWidth - s_margin, std::max(242, height - 2 * s_margin - 1));
    }
    // The old one may still be in the middle of telling of a click.
    if (auto* old = takeCentralWidget())
        old->deleteLater();
    setCentralWidget(center);
    Grow({ width + (m_panel ? s_panelWidth : 0), std::max(height, m_panel ? m_panel->height() + 2 * s_margin : 0) + menuBar()->sizeHint().height() });
    Update();
}

// The window takes its new size in 0.2 s, slowly at both ends. Another mode is empty until
// then, and so is the place of a pane that opens.
void SevenWindow::Grow(QSize wanted)
{
    m_growth.stop();
    m_growth.disconnect();
    bool const isMode = std::exchange(m_isOtherMode, false);
    bool const isAnimated = isVisible() && size() != wanted && ConfigFile::Load(XdgPaths::SettingsFile()).value_or(ConfigFile {}).GetBool("Appearance", "AnimateControls").value_or(true);
    if (!isAnimated) {
        setFixedSize(wanted);
        return;
    }
    QList<QPointer<QWidget>> later;
    for (auto* child : m_center->findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
        if ((isMode || child == m_panel) && !child->isHidden()) {
            child->hide();
            later << child;
        }
    }
    auto const from = size();
    m_growth.setStartValue(0.0);
    m_growth.setEndValue(1.0);
    m_growth.setDuration(200);
    m_growth.setEasingCurve(QEasingCurve::InOutSine);
    connect(&m_growth, &QVariantAnimation::valueChanged, this, [this, from, wanted](QVariant const& value) {
        double const part = value.toDouble();
        setFixedSize(from + (wanted - from) * part);
    });
    connect(&m_growth, &QVariantAnimation::finished, this, [this, wanted, later] {
        setFixedSize(wanted);
        for (auto const& child : later) {
            if (child)
                child->show();
        }
    });
    m_growth.start();
}

// Numbers

Number SevenWindow::Value() const
{
    if (m_typed.isEmpty())
        return m_value;
    auto text = m_typed;
    if (auto const at = text.indexOf(QLatin1Char('e')); at >= 0 && !text.back().isDigit())
        text = text.left(at);
    return std::strtold(text.toLatin1().constData(), nullptr);
}

std::int64_t SevenWindow::Whole() const { return m_typed.isEmpty() ? m_whole : FromBase(m_typed.toStdString(), m_base, m_bits).value_or(0); }

QString SevenWindow::Format(Number value) const
{
    char text[64];
    auto const size = std::abs(value);
    if (m_isExponential || (value != 0 && (size >= 1e16L || size < 1e-9L))) {
        std::snprintf(text, sizeof text, "%.*Le", s_digits - 1, value);
        auto result = QString::fromLatin1(text);
        auto const at = result.indexOf(QLatin1Char('e'));
        auto front = result.left(at);
        auto exponent = result.mid(at + 2);
        while (exponent.size() > 1 && exponent.startsWith(QLatin1Char('0')))
            exponent.remove(0, 1);
        while (front.endsWith(QLatin1Char('0')))
            front.chop(1);
        return front.replace(QLatin1Char('.'), QLocale().decimalPoint()) + QLatin1Char('e') + result[at + 1] + exponent;
    }
    int const before = size >= 1 ? int(std::floor(std::log10l(size))) + 1 : 1;
    std::snprintf(text, sizeof text, "%.*Lf", std::max(0, s_digits - before), value);
    auto result = QString::fromLatin1(text);
    if (result.contains(QLatin1Char('.'))) {
        while (result.endsWith(QLatin1Char('0')))
            result.chop(1);
        if (result.endsWith(QLatin1Char('.')))
            result.chop(1);
    }
    if (result == QLatin1String("-0"))
        result = QStringLiteral("0");
    return Grouped(result);
}

QString SevenWindow::ShownText() const
{
    if (!m_error.isEmpty())
        return m_error;
    if (IsProgrammer()) {
        auto text = QString::fromStdString(InBase(Whole(), m_base, m_bits));
        if (m_isGrouped) {
            int const size = m_base == 10 ? 3 : m_base == 8 ? 3 : 4;
            auto const sign = m_base == 10 ? QLocale().groupSeparator() : QStringLiteral(" ");
            for (auto i = text.size() - size; i > (text.startsWith(QLatin1Char('-')) ? 1 : 0); i -= size)
                text.insert(i, sign);
        }
        return text;
    }
    return m_typed.isEmpty() ? Format(m_value) : Grouped(m_typed);
}

QString SevenWindow::Grouped(QString text) const
{
    auto const end = [&] {
        for (qsizetype i = 0; i < text.size(); ++i) {
            if (text[i] == QLatin1Char('.') || text[i] == QLatin1Char('e'))
                return i;
        }
        return text.size();
    }();
    if (auto const point = text.indexOf(QLatin1Char('.')); point >= 0)
        text.replace(point, 1, QLocale().decimalPoint());
    if (m_isGrouped) {
        for (auto i = end - 3; i > (text.startsWith(QLatin1Char('-')) ? 1 : 0); i -= 3)
            text.insert(i, QLocale().groupSeparator());
    }
    return text;
}

void SevenWindow::Fail(QString const& message)
{
    ClearAll();
    m_error = message;
}

void SevenWindow::Show(Number value)
{
    if (!std::isfinite(value)) {
        Fail(tr("Invalid input"));
        return;
    }
    m_value = value;
    m_typed.clear();
    m_isNew = true;
    m_hasOperand = true;
}

void SevenWindow::ShowWhole(std::int64_t value)
{
    m_whole = value;
    m_typed.clear();
    m_isNew = true;
    m_hasOperand = true;
}

// Typing

void SevenWindow::Digit(QChar digit)
{
    m_error.clear();
    if (m_isNew) {
        // What was the operand is replaced.
        if (!m_operand.isEmpty())
            m_operand.clear();
        m_typed.clear();
        m_isNew = false;
    }
    m_hasOperand = true;
    if (digit == QLatin1Char('e')) {
        if (!m_typed.contains(QLatin1Char('e')))
            m_typed = (m_typed.isEmpty() ? QStringLiteral("0") : m_typed) + QStringLiteral("e+");
        return;
    }
    auto next = m_typed == QLatin1String("0") ? QString(digit) : m_typed == QLatin1String("-0") ? QStringLiteral("-") + digit : m_typed + digit;
    if (IsProgrammer()) {
        if (!FromBase(next.toStdString(), m_base, m_bits))
            return;
    } else if (auto const at = next.indexOf(QLatin1Char('e')); at >= 0 ? next.size() - at > 6 : std::ranges::count_if(next, [](QChar c) { return c.isDigit(); }) > s_digits) {
        return;
    }
    m_typed = next;
}

void SevenWindow::Point()
{
    if (IsProgrammer())
        return;
    if (m_isNew)
        Digit(u'0');
    if (!m_typed.contains(QLatin1Char('.')) && !m_typed.contains(QLatin1Char('e')))
        m_typed += QLatin1Char('.');
}

void SevenWindow::Backspace()
{
    m_error.clear();
    if (m_typed.isEmpty()) // Results stay.
        return;
    m_typed.chop(m_typed.endsWith(QLatin1String("e+")) || m_typed.endsWith(QLatin1String("e-")) ? 2 : 1);
    if (m_typed.isEmpty() || m_typed == QLatin1String("-"))
        m_typed = QStringLiteral("0");
}

void SevenWindow::ClearEntry()
{
    m_error.clear();
    m_typed.clear();
    m_operand.clear();
    m_value = 0;
    m_whole = 0;
    m_isNew = true;
}

void SevenWindow::ClearAll()
{
    ClearEntry();
    m_expression.clear();
    m_real.Clear();
    m_integers.Clear();
    m_repeated.reset();
    m_hasOperand = false;
}

void SevenWindow::Negate()
{
    if (!m_error.isEmpty())
        return;
    if (IsProgrammer()) {
        ShowWhole(ComputeWhole(0, Binary::Subtract, Whole(), m_bits).value_or(0));
        return;
    }
    if (auto const at = m_typed.indexOf(QLatin1Char('e')); at >= 0) {
        m_typed[at + 1] = m_typed[at + 1] == QLatin1Char('-') ? QLatin1Char('+') : QLatin1Char('-');
    } else if (!m_typed.isEmpty()) {
        m_typed = m_typed.startsWith(QLatin1Char('-')) ? m_typed.mid(1) : QLatin1Char('-') + m_typed;
    } else {
        auto const before = Operand();
        Show(m_value == 0 ? 0 : -m_value);
        m_operand = QStringLiteral("negate(%1)").arg(before);
    }
}

// Calculating

QString SevenWindow::Operand()
{
    if (!m_operand.isEmpty())
        return m_operand;
    return IsProgrammer() ? QString::fromStdString(InBase(Whole(), m_base, m_bits)) : Format(Value());
}

void SevenWindow::Operate(Binary operation, QString const& sign)
{
    if (!m_error.isEmpty())
        return;
    m_repeated.reset();
    bool const hasPrecedence = m_mode != Mode::Standard;
    if (!m_hasOperand && (IsProgrammer() ? m_integers.IsWaiting() : m_real.IsWaiting())) {
        // Another operator instead of the last one
        IsProgrammer() ? m_integers.Replace(operation, hasPrecedence) : m_real.Replace(operation, hasPrecedence);
        m_expression.truncate(m_expression.lastIndexOf(QLatin1Char(' ')));
        m_expression += QLatin1Char(' ') + sign;
        return;
    }
    auto const operand = Operand();
    m_expression += (m_expression.isEmpty() || m_expression.endsWith(QLatin1Char('(')) || operand.isEmpty() ? QString() : QStringLiteral(" ")) + operand + QLatin1Char(' ') + sign;
    bool isGood = false;
    if (IsProgrammer()) {
        if (auto const result = m_integers.Push(Whole(), operation, hasPrecedence)) {
            ShowWhole(*result);
            isGood = true;
        }
    } else if (auto const result = m_real.Push(Value(), operation, hasPrecedence)) {
        Show(*result);
        isGood = true;
    }
    if (!isGood) {
        Fail(tr("Cannot divide by zero"));
        return;
    }
    m_operand.clear();
    m_hasOperand = false;
    m_repeated = { operation, sign };
}

void SevenWindow::Equals()
{
    if (!m_error.isEmpty()) {
        ClearAll();
        return;
    }
    bool const isWaiting = !m_expression.isEmpty();
    auto expression = m_expression;
    auto const operand = Operand();
    if (!expression.endsWith(QLatin1Char(')')) || m_hasOperand)
        expression += (expression.isEmpty() || expression.endsWith(QLatin1Char('(')) ? QString() : QStringLiteral(" ")) + operand;
    for (int i = IsProgrammer() ? m_integers.Brackets() : m_real.Brackets(); i > 0; --i)
        expression += QLatin1Char(')');
    QString result;
    if (isWaiting) {
        // Pressed again, it does the last step once more.
        m_repeatedValue = Value();
        m_repeatedWhole = Whole();
        auto const last = m_repeated;
        if (IsProgrammer()) {
            auto const value = m_integers.Finish(Whole());
            if (!value)
                return Fail(tr("Cannot divide by zero"));
            ShowWhole(*value);
        } else {
            auto const value = m_real.Finish(Value());
            if (!value)
                return Fail(tr("Cannot divide by zero"));
            Show(*value);
        }
        m_repeated = last;
    } else if (m_repeated) {
        if (IsProgrammer()) {
            expression += QStringLiteral(" %1 %2").arg(m_repeated->second, QString::fromStdString(InBase(m_repeatedWhole, m_base, m_bits)));
            auto const value = ComputeWhole(Whole(), m_repeated->first, m_repeatedWhole, m_bits);
            if (!value)
                return Fail(tr("Cannot divide by zero"));
            ShowWhole(*value);
        } else {
            expression += QStringLiteral(" %1 %2").arg(m_repeated->second, Format(m_repeatedValue));
            auto const value = ComputeReal(Value(), m_repeated->first, m_repeatedValue);
            if (!value)
                return Fail(tr("Cannot divide by zero"));
            Show(*value);
        }
    } else {
        IsProgrammer() ? ShowWhole(Whole()) : Show(Value());
    }
    m_history.push_back({ expression, ShownText() });
    if (m_history.size() > 100)
        m_history.erase(m_history.begin());
    m_expression.clear();
    m_operand.clear();
}

void SevenWindow::Open()
{
    if (!m_error.isEmpty())
        return;
    if ((IsProgrammer() ? m_integers.Brackets() : m_real.Brackets()) >= 25)
        return;
    IsProgrammer() ? m_integers.Open() : m_real.Open();
    m_expression += (m_expression.isEmpty() || m_expression.endsWith(QLatin1Char('(')) ? QString() : QStringLiteral(" ")) + QLatin1Char('(');
    ClearEntry();
    m_hasOperand = false;
}

void SevenWindow::Close()
{
    if (!m_error.isEmpty() || (IsProgrammer() ? m_integers.Brackets() : m_real.Brackets()) == 0)
        return;
    // Everything in the brackets becomes one operand.
    auto const operand = Operand();
    int depth = 0;
    auto at = m_expression.size() - 1;
    for (; at >= 0; --at) {
        if (m_expression[at] == QLatin1Char(')'))
            ++depth;
        else if (m_expression[at] == QLatin1Char('(') && depth-- == 0)
            break;
    }
    auto const inside = m_expression.mid(at) + (m_expression.endsWith(QLatin1Char('(')) ? QString() : QStringLiteral(" ")) + operand + QLatin1Char(')');
    m_expression = m_expression.left(at).trimmed();
    bool isGood = false;
    if (IsProgrammer()) {
        if (auto const value = m_integers.Close(Whole())) {
            ShowWhole(*value);
            isGood = true;
        }
    } else if (auto const value = m_real.Close(Value())) {
        Show(*value);
        isGood = true;
    }
    if (!isGood)
        return Fail(tr("Cannot divide by zero"));
    m_operand = inside;
}

void SevenWindow::Apply(QString const& name, std::function<std::optional<Number>(Number)> function)
{
    if (!m_error.isEmpty())
        return;
    auto const operand = Operand();
    auto const result = function(Value());
    if (!result || !std::isfinite(*result))
        return Fail(name == QLatin1String("reciproc") ? tr("Cannot divide by zero") : tr("Invalid input"));
    Show(*result);
    m_operand = operand.startsWith(QLatin1Char('(')) ? name + operand : QStringLiteral("%1(%2)").arg(name, operand);
}

void SevenWindow::ApplyWhole(QString const& name, std::function<std::int64_t(std::int64_t)> function)
{
    if (!m_error.isEmpty())
        return;
    auto const operand = Operand();
    ShowWhole(FitInto(function(Whole()), m_bits));
    m_operand = QStringLiteral("%1(%2)").arg(name, operand);
}

// So many percent of what comes before the operator
void SevenWindow::Percent()
{
    if (!m_error.isEmpty() || m_mode != Mode::Standard)
        return;
    Show(m_real.IsWaiting() ? m_real.Waiting() * Value() / 100 : 0);
    m_operand = Format(m_value);
}

void SevenWindow::Memory(QChar what)
{
    if (!m_error.isEmpty())
        return;
    auto const value = IsProgrammer() ? Number(Whole()) : Value();
    if (what == QLatin1Char('C')) {
        m_memory.reset();
    } else if (what == QLatin1Char('S')) {
        m_memory = value;
    } else if (what == QLatin1Char('+')) {
        m_memory = m_memory.value_or(0) + value;
    } else if (what == QLatin1Char('-')) {
        m_memory = m_memory.value_or(0) - value;
    } else if (m_memory) {
        if (IsProgrammer())
            ShowWhole(std::abs(*m_memory) < 9.2e18L ? FitInto(std::int64_t(*m_memory), m_bits) : 0);
        else
            Show(*m_memory);
        m_operand.clear();
    }
    if (m_memory && *m_memory == 0)
        m_memory.reset();
    m_isNew = true;
}

void SevenWindow::AddToList()
{
    if (!m_error.isEmpty())
        return;
    m_list.push_back(Value());
    ClearEntry();
    m_display->SetSelected(int(m_list.size()) - 1);
}

void SevenWindow::StatisticsKey(std::optional<Number> value)
{
    if (value)
        Show(*value);
    else
        Fail(tr("Enter data to calculate"));
}

void SevenWindow::ToggleBit(int bit)
{
    if (bit >= m_bits)
        return;
    m_error.clear();
    ShowWhole(FitInto(std::int64_t(std::uint64_t(Whole()) ^ (std::uint64_t(1) << bit)), m_bits));
    Update();
}

void SevenWindow::Paste()
{
    auto text = QApplication::clipboard()->text().trimmed().left(80);
    text.remove(QLocale().groupSeparator()).remove(QLatin1Char(' '));
    if (IsProgrammer()) {
        if (auto const value = FromBase(text.toStdString(), m_base, m_bits))
            ShowWhole(*value);
    } else {
        text.replace(QLocale().decimalPoint(), QLatin1String("."));
        bool isGood = false;
        text.toDouble(&isGood);
        if (auto const value = std::strtold(text.toLatin1().constData(), nullptr); isGood && std::isfinite(value)) {
            m_error.clear();
            Show(value);
        }
    }
    m_operand.clear();
    Update();
}

void SevenWindow::Update()
{
    CalcState state;
    state.text = ShownText();
    state.isError = !m_error.isEmpty();
    state.hasMemory = m_memory.has_value();
    state.expression = m_expression + (m_operand.isEmpty() ? QString() : (m_expression.isEmpty() || m_expression.endsWith(QLatin1Char('(')) ? QString() : QStringLiteral(" ")) + m_operand);
    if (m_mode == Mode::Statistics) {
        state.expression.clear();
        state.count = tr("Count = %1").arg(m_list.size());
        for (auto const value : m_list)
            state.lines << Format(value);
    } else if (m_hasHistory) {
        for (auto const& step : m_history)
            state.lines << step.expression;
    }
    m_display->Set(state);
    if (m_display->bits)
        m_display->bits->Set(std::uint64_t(Whole()), m_bits);
    static QString const s_hex = QStringLiteral("0123456789ABCDEF");
    for (auto* key : std::as_const(m_keys)) {
        auto const& id = key->Id();
        if (IsProgrammer()) {
            if (id == QLatin1String(".") || id == QLatin1String("sqrt") || id == QLatin1String("%") || id == QLatin1String("1/x"))
                key->setEnabled(false);
            else if (id.startsWith(QLatin1String("hex")))
                key->setEnabled(s_hex.indexOf(id.back()) < m_base);
            else if (id.size() == 1 && id[0].isDigit())
                key->setEnabled(id[0].digitValue() < m_base);
        } else if (id == QLatin1String("%")) {
            key->setEnabled(m_mode == Mode::Standard);
        }
    }
}

void SevenWindow::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_F9) {
        Negate();
        Update();
        return;
    }
    auto const text = event->text().toLower();
    if (!text.isEmpty() && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
        for (auto* key : std::as_const(m_keys)) {
            if (key->Shortcuts().contains(text.front())) {
                key->Press();
                return;
            }
        }
    }
    QMainWindow::keyPressEvent(event);
}

}
