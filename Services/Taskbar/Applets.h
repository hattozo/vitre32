// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <LibVitre32Ext/AppletProvider.h>

#include <QWidget>

namespace Vitre32 {

// The CPU and memory graphs, offered through the interface for extensions.
class SystemApplets final : public IAppletProvider {
public:
    std::vector<AppletInfo> Applets() const override;
    std::unique_ptr<IApplet> CreateApplet(std::string const& id) override;
};

// Shows any applet in the taskbar.
class AppletWidget final : public QWidget {
    Q_OBJECT
public:
    AppletWidget(std::unique_ptr<IApplet>, int height, QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    std::unique_ptr<IApplet> m_applet;
};

}
