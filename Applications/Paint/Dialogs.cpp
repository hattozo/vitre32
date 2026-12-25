// SPDX-License-Identifier: BSD-2-Clause
#include "Dialogs.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("Vitre::PaintDialogs", text); }

// The measures of all three are those of Windows 2000.
static void AddButtons(QDialog& dialog, int x, int y)
{
    auto* ok = new QPushButton(Tr("OK"), &dialog);
    ok->setGeometry(x, y, 75, 23);
    ok->setDefault(true);
    auto* cancel = new QPushButton(Tr("Cancel"), &dialog);
    cancel->setGeometry(x, y + 28, 75, 23);
    cancel->setAutoDefault(false);
    QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
}

std::optional<FlipOrRotate> AskForFlipOrRotate(QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr("Flip and Rotate"));
    dialog.setFixedSize(301, 176);
    auto* group = new QGroupBox(Tr("Flip or rotate"), &dialog);
    group->setGeometry(11, 14, 191, 152);
    auto const add = [](QWidget* parent, QString const& text, int x, int y) {
        auto* button = new QRadioButton(text, parent);
        button->setGeometry(x, y, 120, 17);
        return button;
    };
    auto* horizontal = add(group, Tr("&Flip horizontal"), 10, 18);
    auto* vertical = add(group, Tr("Flip &vertical"), 10, 39);
    auto* rotate = add(group, Tr("&Rotate by angle"), 10, 60);
    auto* angles = new QWidget(group); // a group of their own
    angles->setGeometry(63, 82, 120, 62);
    auto* quarter = add(angles, QString::fromUtf8("&90\xc2\xb0"), 0, 0);
    auto* half = add(angles, QString::fromUtf8("&180\xc2\xb0"), 0, 21);
    add(angles, QString::fromUtf8("&270\xc2\xb0"), 0, 42);
    horizontal->setChecked(true);
    quarter->setChecked(true);
    angles->setEnabled(false);
    QObject::connect(rotate, &QRadioButton::toggled, angles, &QWidget::setEnabled);
    AddButtons(dialog, 213, 11);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    FlipOrRotate result;
    result.horizontal = horizontal->isChecked();
    result.vertical = vertical->isChecked();
    if (rotate->isChecked())
        result.degrees = quarter->isChecked() ? 90 : half->isChecked() ? 180 : 270;
    return result;
}

std::optional<StretchAndSkew> AskForStretchAndSkew(QWidget* parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr("Stretch and Skew"));
    dialog.setFixedSize(347, 246);
    auto const group = [&](QString const& title, int y, char const* first, char const* second, QString const& unit, QString const& value) {
        auto* box = new QGroupBox(title, &dialog);
        box->setGeometry(11, y, 238, 108);
        std::pair<QLineEdit*, QLineEdit*> edits;
        int row = 0;
        for (auto const& [text, icon, edit] : { std::tuple { row ? QString() : Tr("&Horizontal:"), first, &edits.first }, { Tr("&Vertical:"), second, &edits.second } }) {
            auto* picture = new QLabel(box);
            picture->setPixmap(QIcon::fromTheme(QLatin1String(icon)).pixmap(32, 32));
            picture->setGeometry(10, 16 + row * 41, 34, 34);
            *edit = new QLineEdit(value, box);
            (*edit)->setGeometry(131, 24 + row * 39, 48, 20);
            auto* label = new QLabel(text, box);
            label->setBuddy(*edit);
            label->setGeometry(68, 26 + row * 39, 62, 16);
            (new QLabel(unit, box))->setGeometry(184, 26 + row * 39, 50, 16);
            ++row;
        }
        return edits;
    };
    auto const stretch = group(Tr("Stretch"), 10, "paint-stretch-horizontal", "paint-stretch-vertical", QStringLiteral("%"), QStringLiteral("100"));
    auto const skew = group(Tr("Skew"), 124, "paint-skew-horizontal", "paint-skew-vertical", Tr("Degrees"), QStringLiteral("0"));
    AddButtons(dialog, 261, 11);
    stretch.first->selectAll();
    stretch.first->setFocus();
    while (dialog.exec() == QDialog::Accepted) {
        StretchAndSkew const result { stretch.first->text().toInt(), stretch.second->text().toInt(), skew.first->text().toInt(), skew.second->text().toInt() };
        auto const isPercent = [](int value) { return value >= 1 && value <= 500; };
        auto const isAngle = [](int value) { return value >= -89 && value <= 89; };
        if (!isPercent(result.stretchHorizontal) || !isPercent(result.stretchVertical)) {
            QMessageBox::warning(&dialog, Tr("Paint"), Tr("Please enter an integer between 1 and 500."));
            continue;
        }
        if (!isAngle(result.skewHorizontal) || !isAngle(result.skewVertical)) {
            QMessageBox::warning(&dialog, Tr("Paint"), Tr("Please enter an integer between -89 and 89."));
            continue;
        }
        return result;
    }
    return {};
}

std::optional<Attributes> AskForAttributes(QWidget* parent, QSize size, QString const& file)
{
    static constexpr double dpi = 96;
    static constexpr int largest = 20000;
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr("Attributes"));
    dialog.setFixedSize(353, 184);
    QFileInfo const info(file);
    auto const unknown = Tr("Not Available");
    auto const text = [&](QString const& name, QString const& value, int y) {
        (new QLabel(name, &dialog))->setGeometry(20, y, 78, 16);
        (new QLabel(value, &dialog))->setGeometry(100, y, 160, 16);
    };
    text(Tr("File last saved:"), info.exists() ? QLocale().toString(info.lastModified(), QLocale::ShortFormat) : unknown, 11);
    text(Tr("Size on disk:"), info.exists() ? Tr("%1 bytes").arg(QLocale().toString(info.size())) : unknown, 28);
    auto* width = new QLineEdit(&dialog);
    width->setGeometry(63, 53, 48, 20);
    auto* height = new QLineEdit(&dialog);
    height->setGeometry(185, 53, 48, 20);
    for (auto const& [name, edit, x] : { std::tuple { Tr("&Width:"), width, 20 }, { Tr("&Height:"), height, 138 } }) {
        auto* label = new QLabel(name, &dialog);
        label->setBuddy(edit);
        label->setGeometry(x, 55, 44, 16);
    }
    auto* units = new QGroupBox(Tr("Units"), &dialog);
    units->setGeometry(11, 81, 231, 44);
    auto* colors = new QGroupBox(Tr("Colors"), &dialog);
    colors->setGeometry(11, 133, 231, 44);
    auto const add = [](QWidget* box, QString const& name, int x) {
        auto* button = new QRadioButton(name, box);
        button->setGeometry(x, 18, 108, 17);
        return button;
    };
    auto* inches = add(units, Tr("&Inches"), 10);
    auto* centimeters = add(units, Tr("C&m"), 85);
    auto* pixels = add(units, Tr("&Pixels"), 148);
    auto* mono = add(colors, Tr("&Black and white"), 10);
    add(colors, Tr("Co&lors"), 148)->setChecked(true);
    pixels->setChecked(true);
    auto const factor = [&] { return inches->isChecked() ? dpi : centimeters->isChecked() ? dpi / 2.54 : 1.0; };
    double last = 1;
    auto const show = [&](QSizeF const& value) {
        int const digits = pixels->isChecked() ? 0 : 2;
        width->setText(QLocale().toString(value.width() / factor(), 'f', digits).remove(QLocale().groupSeparator()));
        height->setText(QLocale().toString(value.height() / factor(), 'f', digits).remove(QLocale().groupSeparator()));
    };
    show(size);
    for (auto* unit : { inches, centimeters, pixels }) {
        QObject::connect(unit, &QRadioButton::toggled, &dialog, [&](bool on) {
            if (!on)
                return;
            show(QSizeF(QLocale().toDouble(width->text()), QLocale().toDouble(height->text())) * last);
            last = factor();
        });
    }
    AddButtons(dialog, 264, 11);
    auto* defaults = new QPushButton(Tr("&Default"), &dialog);
    defaults->setGeometry(264, 67, 75, 23);
    defaults->setAutoDefault(false);
    QObject::connect(defaults, &QPushButton::clicked, &dialog, [&] { show(QSizeF(512, 384)); });
    width->selectAll();
    width->setFocus();
    while (dialog.exec() == QDialog::Accepted) {
        QSize const wanted(qRound(QLocale().toDouble(width->text()) * factor()), qRound(QLocale().toDouble(height->text()) * factor()));
        if (wanted.width() >= 1 && wanted.height() >= 1 && wanted.width() <= largest && wanted.height() <= largest)
            return Attributes { wanted, mono->isChecked() };
        QMessageBox::warning(&dialog, Tr("Paint"), Tr("Pictures must be at least one pixel and at most %1 pixels on each side.").arg(largest));
    }
    return {};
}

}
