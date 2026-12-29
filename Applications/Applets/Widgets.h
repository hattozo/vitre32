// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>

#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QSlider>

namespace Vitre {

// What all applets are made of. The places are those of Windows 2000.
QLabel* Text(QWidget* parent, QString const& text, int x, int y, int width, int height = 15);
QLabel* Picture(QWidget* parent, char const* icon, int x, int y);
QSlider* Slider(QWidget* parent, int x, int y, int width, int steps, QString const& name);
QPushButton* Button(QWidget* parent, QString const& text, int x, int y, int width = 75);

// Each opens its window. Empty arguments except for files.
void ShowKeyboard();
void ShowAccessibility();
void ShowPower(QString const& page);
void ShowRegional();
void ShowDefaults();
void ShowDesktopIcons();
void ShowFonts(QString const& file);
void ShowUsers();
void ShowUsersOfXp(QString const& page); // such as "picture"; none for the first one
void ShowNetwork();
void ShowMobility(); // since Windows 7
void ShowPerformance();
void ShowCleanup();
void ShowCharacterMap();
void ShowStickyNotes();
void ShowSystemInformation();
void ShowSystemConfiguration(); // msconfig
void ShowGameControllers();
void ShowMagnifier();
void ShowPrinters();
void ShowRecorder();
void ShowIndexing(); // since Windows Vista
void ShowBoot();
void ShowSecurityCenter(); // of Windows XP

}
