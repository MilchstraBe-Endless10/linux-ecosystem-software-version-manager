// Compiled into the acceptance executable only. Never send desktop input.
static int reviewFrontend(QQuickWindow *window, SoftwareModel &model, const QDir &out)
{
    if (QGuiApplication::platformName() != QStringLiteral("offscreen") || !out.exists())
        return 60;
    QElapsedTimer heartbeat;
    heartbeat.start();
    QVector<qint64> gaps;
    QTimer pulse;
    pulse.setInterval(50);
    QObject::connect(&pulse, &QTimer::timeout, &pulse, [&] { gaps.append(heartbeat.restart()); });
    pulse.start();
    if (!QTest::qWaitFor([&] { return !model.scanRunning() && window->isExposed(); }, 120000)
        || model.recordCount() <= 0)
        return 61;
    const int rows = model.recordCount();
    const QStringList routes = {"workbench", "software-list", "agents", "updates",
                                "sources", "insights", "recovery", "settings"};
    for (auto size : {QSize(1672,941), QSize(1280,720), QSize(1024,600), QSize(900,600)}) {
        window->resize(size);
        if (!QTest::qWaitFor([&] { return window->size() == size; }))
            return 62;
        for (const auto &route : routes) {
            const QString name = QStringLiteral("%1-%2x%3.png").arg(route)
                .arg(size.width()).arg(size.height());
            auto *nav = findAcceptanceItem(window, "navItem_" + route);
            if (!acceptanceClick(window, nav)
                || !QTest::qWaitFor([&] { return window->property("currentPageId").toString() == route; })) {
                qCritical() << "Navigation failed" << name;
                return 63;
            }
            auto *panel = findAcceptanceItem(window, QStringLiteral("routedPage"));
            const bool moving = panel && panel->property("routeOpacity").toReal() < 1;
            if (!panel || !QTest::qWaitFor([&] {
                return route == "workbench" || (panel->isVisible()
                    && panel->property("routeOpacity").toReal() == 1
                    && panel->property("routeOffset").toReal() == 0);
            })) return 64;
            window->update();
            QTest::qWait(120); // settle asynchronous artwork, not used as proof of navigation
            const auto image = window->grabWindow();
            QFile file(out.filePath(name));
            if (image.size() != size || model.recordCount() != rows
                || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                || !image.save(&file, "PNG")) return 65;
            qInfo() << "Captured" << name << "records" << rows << "transitionObserved" << moving;
            if (route == "settings" && size.width() == 1672
                && qEnvironmentVariableIntValue("COSMOS_REVIEW_EXPECT_CLI") == 1) {
                // Use the isolated real CLI policy file. No package, version or
                // run is injected into the model by this observer.
                auto *selector = findAcceptanceItem(window, "checkPolicyInstanceSelector");
                auto *previous = findAcceptanceItem(window, "checkPolicyPreviousOutcome");
                const auto items = model.updateCheckPolicyItems();
                if (!selector || !previous || selector->property("count").toInt() != items.size())
                    return 67;
                const int priorIndex = selector->property("currentIndex").toInt();
                int matched = 0;
                for (qsizetype i = 0; i < items.size(); ++i) {
                    const auto row = items.at(i).toMap();
                    if (!row.value("runId").toString().startsWith("headless-update-report-")
                        || row.value("lastOutcome").toString() != "success")
                        continue;
                    const auto identity = row.value("instanceId").toString();
                    if (identity.isEmpty() || !selector->setProperty("currentIndex", int(i))
                        || !QTest::qWaitFor([&] {
                            const auto text = previous->property("text").toString();
                            return previous->isVisible() && selector->property("currentValue").toString() == identity
                                && text.contains(QStringLiteral("无头报告"))
                                && text.contains(QStringLiteral("查询成功"))
                                && text.contains(QStringLiteral("仅上次尝试"));
                        })) return 68;
                    ++matched;
                }
                selector->setProperty("currentIndex", priorIndex);
                qInfo() << "CLI previous successful checks matched by instance in QML" << matched;
                if (matched == 0) return 69;
            }
        }
    }
    pulse.stop();
    if (qEnvironmentVariableIntValue("COSMOS_REVIEW_BRANDS") == 1) {
        window->resize(1672, 941);
        if (!QTest::qWaitFor([&] { return window->size() == QSize(1672, 941); }))
            return 70;
        auto *nav = findAcceptanceItem(window, QStringLiteral("navItem_software-list"));
        if (!acceptanceClick(window, nav) || !QTest::qWaitFor([&] {
                return window->property("currentPageId").toString() == "software-list";
            })) return 70;
        auto *panel = findAcceptanceItem(window, QStringLiteral("detailPanel"));
        auto *page = findAcceptanceItem(window, QStringLiteral("routedPage"));
        if (!panel || !page) return 70;
        QSet<QString> captured;
        QList<QImage> crops;
        QMap<QString, int> methods;
        for (int row = 0; row < model.visibleCount(); ++row) {
            const auto record = model.recordAt(row);
            const auto key = record.value("iconName").toString();
            if (record.value("identityManager") == "pacman") {
                auto validation = record.value("installationValidation").toStringList();
                ++methods[validation.isEmpty() ? QStringLiteral("unrecorded") : validation.join("+")];
            }
            if ((!key.startsWith("cosmos-brand-") && !key.startsWith("cosmos-local-"))
                || captured.contains(key) || key.contains('/') || key.contains(".."))
                continue;
            if (!QMetaObject::invokeMethod(window, "setSelected", Q_ARG(QVariant, QVariant(row)),
                    Q_ARG(QVariant, QVariant(true)), Q_ARG(QVariant, QVariant(true)))) return 71;
            auto *logo = findAcceptanceItem(window, QStringLiteral("detailHeaderAppIcon"));
            if (!logo || !QTest::qWaitFor([&] {
                const auto visibleRecord = window->property("selectedRecord").value<QJSValue>().toVariant().toMap();
                const auto id = window->property("selectedRecord").toMap().value("instanceId");
                return (id == record.value("instanceId")
                    || visibleRecord.value("instanceId") == record.value("instanceId"))
                    && panel->opacity() == 1 && panel->scale() == 1
                    && page->property("routeOpacity").toReal() == 1
                    && panel->height() > 700 && logo->width() >= 60
                    && logo->isVisible() && logo->property("status").toInt() == 1
                    && logo->property("source").toUrl().path().contains("/assets/logos/");
            })) return 72;
            const auto filename = logo->property("source").toUrl().fileName();
            // A cached image can be Ready while the prior frame is still on
            // screen. Require an actual frame submission for the new binding.
            QSignalSpy rendered(window, &QQuickWindow::frameSwapped);
            window->update();
            if (!QTest::qWaitFor([&] { return !rendered.isEmpty(); })) return 75;
            const auto frame = window->grabWindow();
            const auto rect = logo->mapRectToScene(logo->boundingRect()).toAlignedRect();
            const auto crop = frame.copy(rect);
            if (crops.contains(crop)) return 76;
            crops.append(crop);
            QFile file(out.filePath(key + ".png"));
            if (!frame.rect().contains(rect) || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
                || !crop.save(&file, "PNG")) return 73;
            qInfo() << "Resolved installed icon" << key << filename;
            captured.insert(key);
        }
        qInfo() << "Installation validation methods (libalpm)" << methods;
        if (captured.isEmpty()) return 74;
    }
    std::sort(gaps.begin(), gaps.end());
    if (gaps.isEmpty()) return 66;
    qInfo() << "GUI heartbeat ms samples/p50/p95/max" << gaps.size()
            << gaps[gaps.size()/2] << gaps[gaps.size()*95/100] << gaps.last();
    return 0;
}
