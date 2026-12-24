// SPDX-License-Identifier: BSD-2-Clause
#include "VitreStyle.h"

#include <QStylePlugin>

namespace Vitre {

class StylePlugin final : public QStylePlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QStyleFactoryInterface_iid FILE "Vitre32.json")
public:
    QStyle* create(QString const& key) override
    {
        return key.compare(QLatin1String("vitre32"), Qt::CaseInsensitive) == 0 ? new VitreStyle : nullptr;
    }
};

}

#include "VitreStylePlugin.moc"
