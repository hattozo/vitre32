// SPDX-License-Identifier: BSD-2-Clause
#include "SaverSettings.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>

namespace Vitre {

static QString Tr(char const* text) { return QCoreApplication::translate("ScreenSavers", text); }

bool ChangeSaverOptions(QWidget* parent, QString const& id, QString const& name, ConfigFile& settings)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(Tr("%1 Settings").arg(name));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setSizeConstraint(QLayout::SetFixedSize);
    layout->setContentsMargins(11, 11, 11, 11);
    auto* group = new QGroupBox(name);
    layout->addWidget(group);
    auto* grid = new QGridLayout(group);
    grid->setContentsMargins(11, 8, 11, 11);
    grid->setHorizontalSpacing(12);
    SaverValues const values { id, settings };
    QList<std::pair<char const*, std::function<QString()>>> readers;
    int row = 0;
    for (auto const& option : SaverOptions(id)) {
        using Type = SaverOption::Type;
        auto const add = [&](QWidget* field) {
            auto* label = new QLabel(Tr(option.label));
            label->setBuddy(field);
            grid->addWidget(label, row, 0);
            grid->addWidget(field, row++, 1);
        };
        switch (option.type) {
        case Type::Number: {
            auto* box = new QSpinBox;
            box->setRange(option.least, option.most);
            box->setValue(values.Number(option.key));
            add(box);
            readers.append({ option.key, [box] { return QString::number(box->value()); } });
            break;
        }
        case Type::Switch: {
            auto* box = new QCheckBox(Tr(option.label));
            box->setChecked(values.IsOn(option.key));
            grid->addWidget(box, row++, 0, 1, 2);
            readers.append({ option.key, [box] { return box->isChecked() ? QStringLiteral("1") : QStringLiteral("0"); } });
            break;
        }
        case Type::Choice: {
            auto* box = new QComboBox;
            box->addItems(option.choices);
            box->setCurrentIndex(values.Number(option.key));
            add(box);
            readers.append({ option.key, [box] { return QString::number(box->currentIndex()); } });
            break;
        }
        case Type::Text: {
            auto* box = new QLineEdit(values.Text(option.key));
            box->setMinimumWidth(190);
            box->setMaxLength(200);
            add(box);
            readers.append({ option.key, [box] { return box->text(); } });
            break;
        }
        case Type::Color:
        case Type::Folder: {
            bool const isColor = option.type == Type::Color;
            auto* button = new QPushButton;
            button->setAutoDefault(false);
            auto const show = [button, isColor](QString const& value) {
                button->setProperty("value", value);
                if (!isColor) {
                    button->setText(value.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) : value);
                    return;
                }
                QPixmap sample(48, 11);
                sample.fill(QColor(value));
                button->setIcon(sample);
                button->setIconSize(sample.size());
            };
            show(values.Text(option.key));
            add(button);
            QObject::connect(button, &QPushButton::clicked, &dialog, [&dialog, button, show, isColor] {
                auto const now = button->property("value").toString();
                if (isColor) {
                    if (auto const color = QColorDialog::getColor(QColor(now), &dialog); color.isValid())
                        show(color.name());
                } else if (auto const folder = QFileDialog::getExistingDirectory(&dialog, Tr("Browse For Folder"), now); !folder.isEmpty()) {
                    show(folder);
                }
            });
            readers.append({ option.key, [button] { return button->property("value").toString(); } });
            break;
        }
        }
    }
    if (row == 0)
        grid->addWidget(new QLabel(Tr("This screen saver has no options that you can set.")), 0, 0);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted)
        return false;
    for (auto const& [key, read] : std::as_const(readers)) {
        // One line for each value
        settings.Set("ScreenSaver", id.toStdString() + key, read().replace(QLatin1Char('\n'), QLatin1Char(' ')).toStdString());
    }
    return true;
}

}
