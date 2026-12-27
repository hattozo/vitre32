// SPDX-License-Identifier: BSD-2-Clause
#pragma once

#include <QDialog>
#include <QIcon>

#include <functional>

namespace Vitre {

// "AutoPlay": what to do with a drive or a disc that was just put in, since Windows XP
class AutoPlayWindow final : public QDialog {
public:
    struct Choice {
        QIcon icon;
        QString name;
        QString program; // in a second line, or empty
        std::function<void()> act;
        int remembered { 0 }; // an AutoPlay::Action for "Always do this"
    };
    // `key` is the kind in the settings, and `kind` its name.
    AutoPlayWindow(QIcon const&, QString const& name, QString const& key, QString const& kind, QList<Choice>);
};

}
