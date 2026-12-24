// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDialog>
#include <QFileInfo>

namespace Vitre32 {

class PropertiesDialog final : public QDialog {
    Q_OBJECT
public:
    explicit PropertiesDialog(QFileInfo const&, QWidget* parent = nullptr);
};

}
