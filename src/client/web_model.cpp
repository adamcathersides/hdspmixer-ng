// SPDX-License-Identifier: GPL-2.0-or-later
#include "client/web_model.h"

#include <QVariantMap>

#include <utility>

namespace hdsp {

void WebModel::set(const WebEvent &event)
{
    event_ = event;
    QVariantList browsers, waiting;
    for (const WebEvent::Browser &browser : event.browsers)
        browsers.append(QVariantMap{ { QStringLiteral("id"), browser.id },
                                     { QStringLiteral("name"), browser.name },
                                     { QStringLiteral("present"), browser.present } });
    for (const WebEvent::Waiting &browser : event.waiting)
        waiting.append(QVariantMap{ { QStringLiteral("id"), browser.id },
                                    { QStringLiteral("name"), browser.name },
                                    { QStringLiteral("code"), browser.code } });
    if (std::exchange(browsers_, browsers) != browsers)
        emit browsersChanged();
    if (std::exchange(waiting_, waiting) != waiting)
        emit waitingChanged();
    show();
}

void WebModel::setColors(const QVariantMap &colors)
{
    if (colors == colors_)
        return;
    colors_ = colors;
    emit colorsChanged();
    tellColors();
}

void WebModel::tellColors()
{
    WebColors colors;
    for (auto it = colors_.begin(); it != colors_.end(); ++it)
        colors[it.key()] = it->toString();
    if (!colors.isEmpty())
        emit wanted(SetWebColors{ colors });
}

void WebModel::changeNetwork(const NetworkSettings &network)
{
    if (network == event_.settings)
        return;
    WebEvent event = event_;
    static_cast<NetworkSettings &>(event.settings) = network;
    set(event);
    emit wanted(SetWeb{ event.settings });
}

void WebModel::refresh()
{
    emit wanted(GetWeb{});
}

void WebModel::allow(int id)
{
    emit wanted(WebAllow{ id });
}

void WebModel::remove(int id)
{
    emit wanted(WebRemove{ id });
}

} // namespace hdsp
