// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Capture/Capture.h>

#include <QDialog>

class QDialogButtonBox;
class QListWidget;

namespace Vitre32 {

class Launcher;

// Asks what to share.
class SourceDialog final : public QDialog {
    Q_OBJECT
public:
    struct Choice {
        bool isWindow;
        QString id;
    };

    SourceDialog(CaptureDisplay const&, Launcher&, QString const& program, bool screens, bool windows, bool multiple);

    std::vector<Choice> Choices() const;

private:
    void Fill();
    void UpdateButtons();

    CaptureDisplay const& m_display;
    Launcher& m_launcher;
    bool m_screens;
    bool m_windows;
    QListWidget* m_list;
    QDialogButtonBox* m_buttons;
};

}
