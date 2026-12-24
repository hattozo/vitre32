// SPDX-License-Identifier: BSD-2-Clause
#include "Gallery.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenuBar>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolBar>
#include <QTreeWidget>

QWidget* CreateGallery()
{
    auto* window = new QMainWindow;
    window->setWindowTitle("Vitre32 Style Gallery");

    auto* file = window->menuBar()->addMenu("&File");
    file->setObjectName("FileMenu");
    file->addAction(window->style()->standardIcon(QStyle::SP_DirIcon), "&Open...")->setShortcut(QKeySequence("Ctrl+O"));
    file->addAction("&Save")->setEnabled(false);
    file->addSeparator();
    auto* checked = file->addAction("Show &Toolbar");
    checked->setCheckable(true);
    checked->setChecked(true);
    file->addMenu("&Recent")->addAction("None");
    file->addSeparator();
    file->addAction("&Quit", window, &QWidget::close)->setShortcut(QKeySequence("Ctrl+Q"));
    window->menuBar()->addMenu("&Edit")->addAction("Undo");
    window->menuBar()->addMenu("&Help")->addAction("About");

    auto* bar = window->addToolBar("Main");
    bar->addAction(window->style()->standardIcon(QStyle::SP_ArrowBack), "Back");
    bar->addAction(window->style()->standardIcon(QStyle::SP_ArrowForward), "Forward")->setEnabled(false);
    bar->addSeparator();
    auto* toggled = bar->addAction(window->style()->standardIcon(QStyle::SP_DirHomeIcon), "Home");
    toggled->setCheckable(true);
    toggled->setChecked(true);

    auto* tabs = new QTabWidget;
    auto* page = new QWidget;
    auto* grid = new QGridLayout(page);

    auto* buttons = new QGroupBox("Buttons");
    auto* buttonLayout = new QGridLayout(buttons);
    auto* normal = new QPushButton("Normal");
    normal->setObjectName("NormalButton");
    normal->setAutoDefault(false);
    auto* standard = new QPushButton("Default");
    standard->setDefault(true);
    auto* down = new QPushButton("Checked");
    down->setCheckable(true);
    down->setChecked(true);
    auto* disabled = new QPushButton("Disabled");
    disabled->setEnabled(false);
    buttonLayout->addWidget(normal, 0, 0);
    buttonLayout->addWidget(standard, 0, 1);
    buttonLayout->addWidget(down, 1, 0);
    buttonLayout->addWidget(disabled, 1, 1);
    auto* check = new QCheckBox("Check box");
    check->setChecked(true);
    auto* partial = new QCheckBox("Partial");
    partial->setTristate(true);
    partial->setCheckState(Qt::PartiallyChecked);
    auto* radio = new QRadioButton("Radio on");
    radio->setChecked(true);
    buttonLayout->addWidget(check, 2, 0);
    buttonLayout->addWidget(partial, 2, 1);
    buttonLayout->addWidget(radio, 3, 0);
    buttonLayout->addWidget(new QRadioButton("Radio off"), 3, 1);
    grid->addWidget(buttons, 0, 0);

    auto* inputs = new QGroupBox("Inputs");
    auto* inputLayout = new QGridLayout(inputs);
    inputLayout->addWidget(new QLineEdit("Text"), 0, 0, 1, 2);
    auto* combo = new QComboBox;
    combo->addItems({ "Combo box", "Second" });
    auto* spin = new QSpinBox;
    spin->setValue(42);
    inputLayout->addWidget(combo, 1, 0);
    inputLayout->addWidget(spin, 1, 1);
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setTickPosition(QSlider::TicksBelow);
    slider->setValue(40);
    inputLayout->addWidget(slider, 2, 0, 1, 2);
    auto* progress = new QProgressBar;
    progress->setValue(60);
    inputLayout->addWidget(progress, 3, 0, 1, 2);
    auto* scroll = new QScrollBar(Qt::Horizontal);
    scroll->setRange(0, 100);
    scroll->setValue(30);
    inputLayout->addWidget(scroll, 4, 0, 1, 2);
    grid->addWidget(inputs, 0, 1);

    auto* tree = new QTreeWidget;
    tree->setHeaderLabels({ "Name" });
    auto* root = new QTreeWidgetItem(tree, { "/" });
    auto* home = new QTreeWidgetItem(root, { "home" });
    new QTreeWidgetItem(home, { "anon" });
    new QTreeWidgetItem(root, { "dev" });
    new QTreeWidgetItem(new QTreeWidgetItem(root, { "etc" }), { "hidden" });
    root->setExpanded(true);
    home->setExpanded(true);
    tree->setCurrentItem(home);
    grid->addWidget(tree, 1, 0);

    auto* table = new QTableWidget(12, 2);
    table->setHorizontalHeaderLabels({ "Process", "CPU" });
    table->setItem(0, 0, new QTableWidgetItem("WindowServer"));
    table->setItem(0, 1, new QTableWidgetItem("4%"));
    grid->addWidget(table, 1, 1);

    tabs->addTab(new QWidget, "Processes");
    tabs->addTab(page, "Performance");
    tabs->addTab(new QWidget, "Storage");
    tabs->addTab(new QWidget, "Network");
    tabs->setCurrentIndex(1);
    window->setCentralWidget(tabs);

    window->statusBar()->addWidget(new QLabel("14 items (51.1 KiB)"), 1);
    window->resize(640, 520);
    return window;
}
