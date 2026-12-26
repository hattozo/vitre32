// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitreSettings/SettingsWindow.h>
#include <LibVitreShell/Volume.h>

#include <QMap>

class QCheckBox;
class QLabel;
class QComboBox;
class QPushButton;
class QSlider;
class QToolButton;
class QTreeWidget;

namespace Vitre {

class SoundsTab final : public SettingsTab {
    Q_OBJECT
public:
    SoundsTab();
    void Load(ConfigFile const&) override;
    void Save(ConfigFile&) override;

private:
    QString Event() const; // the selected one, or nothing
    void ShowScheme(QString const&);
    void ListSchemes();
    void ShowEvent();
    void SetFile(QString const&);
    void SaveAs();
    void LayOutLikeVista();
    QList<QWidget*> m_classic; // what Windows Vista has not
    QPushButton* m_saveAs;
    QLabel* m_schemeLabel;
    QLabel* m_fileLabel;
    void DeleteScheme();
    bool WriteScheme(QString const& name) const;

    QTreeWidget* m_events;
    QComboBox* m_file;
    QToolButton* m_play;
    QPushButton* m_test { nullptr }; // the same since Windows Vista
    QPushButton* m_browse;
    QComboBox* m_schemes;
    QPushButton* m_delete;
    QSlider* m_slider;
    QCheckBox* m_inTaskbar;
    QCheckBox* m_startSound { nullptr }; // since Windows Vista
    Volume m_volume;
    QMap<QString, QString> m_files; // by event, as in a scheme
};

}
