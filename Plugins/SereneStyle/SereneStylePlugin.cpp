// SPDX-License-Identifier: BSD-2-Clause
#include "SereneStyle.h"

#include <QStylePlugin>

namespace Serene {

class StylePlugin final : public QStylePlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QStyleFactoryInterface_iid FILE "Serene.json")
public:
    QStyle* create(QString const& key) override
    {
        return key.compare(QLatin1String("serene"), Qt::CaseInsensitive) == 0 ? new SereneStyle : nullptr;
    }
};

}

#include "SereneStylePlugin.moc"
