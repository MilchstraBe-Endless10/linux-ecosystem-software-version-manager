#include <QAbstractListModel>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QMetaObject>
#include <QPainter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QQuickImageProvider>
#include <QQuickWindow>
#include <QQuickItem>
#include <QScreen>
#include <QSet>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVector>

#include <algorithm>
#include <utility>
#include <vector>
#include <sys/resource.h>
#include <time.h>

#ifndef GUI_POC_SOURCE_DIR
#define GUI_POC_SOURCE_DIR "."
#endif

#ifndef COSMOS_WORKSPACE_ROOT
#define COSMOS_WORKSPACE_ROOT "."
#endif

struct SoftwareRecord {
    QString softwareId;
    QString displayName;
    QString category;
    QString currentVersion;
    QString latestVersion = QStringLiteral("未检查");
    QString source;
    QString instances;
    QString status = QStringLiteral("未检查");
    QString risk = QStringLiteral("未知");
    QString iconName = QStringLiteral("application-x-executable");
    QString description;
    QString scope;
    QString detailLine;
};

struct InventoryScan {
    QVector<SoftwareRecord> records;
    int packageCount = 0;
    int desktopEntryCount = 0;
    int matchedLauncherCount = 0;
    int sourceErrorCount = 0;
    qint64 durationMs = 0;
    QString status;
};

static bool recordMatchesFilter(const SoftwareRecord &record, int filterMode)
{
    switch (filterMode) {
    case 0: return true;
    case 1: return record.softwareId.startsWith(QStringLiteral("pacman:"));
    case 2: return record.category.startsWith(QStringLiteral("桌面应用"));
    default: return false;
    }
}

static QHash<QString, QString> parsePacmanFields(const QByteArray &bytes)
{
    QHash<QString, QString> fields;
    const QStringList lines = QString::fromUtf8(bytes).split(QLatin1Char('\n'));
    for (qsizetype i = 0; i + 1 < lines.size(); ++i) {
        const QString &line = lines[i];
        if (line.size() > 2 && line.startsWith(QLatin1Char('%')) && line.endsWith(QLatin1Char('%')))
            fields.insert(line.mid(1, line.size() - 2), lines[i + 1].trimmed());
    }
    return fields;
}

static QStringList readPacmanDesktopFiles(QIODevice &device)
{
    QStringList result;
    bool inFiles = false;
    while (!device.atEnd()) {
        const QByteArray line = device.readLine().trimmed();
        if (line.size() > 2 && line.startsWith('%') && line.endsWith('%')) {
            inFiles = line == "%FILES%";
            continue;
        }
        if (inFiles && line.startsWith("usr/share/applications/") && line.endsWith(".desktop"))
            result.push_back(QString::fromUtf8(line));
    }
    return result;
}

static QHash<QString, QString> parseDesktopEntry(const QByteArray &bytes)
{
    QHash<QString, QString> fields;
    bool inDesktopEntry = false;
    const QStringList lines = QString::fromUtf8(bytes).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.startsWith(QLatin1Char('['))) {
            inDesktopEntry = line == QStringLiteral("[Desktop Entry]");
            continue;
        }
        if (!inDesktopEntry || line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const qsizetype separator = line.indexOf(QLatin1Char('='));
        if (separator > 0)
            fields.insert(line.left(separator).trimmed(), line.mid(separator + 1).trimmed());
    }
    return fields;
}

struct LocalPackage {
    QString name;
    QString version;
    QString description;
    QString architecture;
    QString databasePath;
};

struct DesktopLauncher {
    QString id;
    QString path;
    QString name;
    QString description;
    QString iconName;
    QString packageOwner;
};

static QString localizedDesktopName(const QHash<QString, QString> &fields)
{
    const QString locale = QLocale::system().name();
    QString name = fields.value(QStringLiteral("Name[") + locale + QLatin1Char(']'));
    if (name.isEmpty())
        name = fields.value(QStringLiteral("Name[") + locale.section(QLatin1Char('_'), 0, 0) + QLatin1Char(']'));
    return name.isEmpty() ? fields.value(QStringLiteral("Name")) : name;
}

static InventoryScan scanLocalInventory()
{
    QElapsedTimer timer;
    timer.start();
    InventoryScan result;
    QHash<QString, LocalPackage> packages;
    QHash<QString, QString> desktopFileOwners;
    const QDir pacmanDirectory(QStringLiteral("/var/lib/pacman/local"));

    if (!pacmanDirectory.exists()) {
        ++result.sourceErrorCount;
    } else {
        const QStringList packageDirectories = pacmanDirectory.entryList(
            QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
        for (const QString &directoryName : packageDirectories) {
            const QString packageDirectory = pacmanDirectory.filePath(directoryName);
            QFile descFile(QDir(packageDirectory).filePath(QStringLiteral("desc")));
            if (!descFile.open(QIODevice::ReadOnly)) {
                ++result.sourceErrorCount;
                continue;
            }
            const auto fields = parsePacmanFields(descFile.readAll());
            LocalPackage package{
                fields.value(QStringLiteral("NAME")),
                fields.value(QStringLiteral("VERSION")),
                fields.value(QStringLiteral("DESC")),
                fields.value(QStringLiteral("ARCH")),
                packageDirectory
            };
            if (package.name.isEmpty() || package.version.isEmpty()) {
                ++result.sourceErrorCount;
                continue;
            }
            packages.insert(package.name, package);

            QFile filesFile(QDir(packageDirectory).filePath(QStringLiteral("files")));
            if (!filesFile.open(QIODevice::ReadOnly))
                continue;
            for (const QString &path : readPacmanDesktopFiles(filesFile))
                desktopFileOwners.insert(QDir::root().filePath(path), package.name);
        }
    }

    QStringList applicationRoots = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    if (applicationRoots.isEmpty())
        applicationRoots = {QStringLiteral("/usr/share/applications"),
                            QDir::home().filePath(QStringLiteral(".local/share/applications"))};
    applicationRoots.removeDuplicates();

    QHash<QString, DesktopLauncher> launchersById;
    for (const QString &rootPath : applicationRoots) {
        const QDir rootDirectory(rootPath);
        if (!rootDirectory.exists())
            continue;
        QDirIterator iterator(rootPath, {QStringLiteral("*.desktop")},
                              QDir::Files | QDir::Readable | QDir::NoSymLinks,
                              QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            const QString path = iterator.next();
            const QFileInfo info(path);
            if (info.size() > 256 * 1024)
                continue;
            const QString id = rootDirectory.relativeFilePath(path).replace(QLatin1Char('/'), QLatin1Char('-'));
            if (launchersById.contains(id))
                continue;
            QFile desktopFile(path);
            if (!desktopFile.open(QIODevice::ReadOnly)) {
                ++result.sourceErrorCount;
                continue;
            }
            const auto fields = parseDesktopEntry(desktopFile.readAll());
            if (fields.value(QStringLiteral("Type")) != QStringLiteral("Application")
                || fields.value(QStringLiteral("Hidden")).compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0
                || fields.value(QStringLiteral("NoDisplay")).compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0) {
                continue;
            }
            QString iconName = fields.value(QStringLiteral("Icon"));
            if (iconName.contains(QLatin1Char('/')) || iconName.contains(QLatin1Char('\\')))
                iconName.clear(); // Use the icon theme only; never load arbitrary paths from desktop files.
            const QString absolutePath = info.absoluteFilePath();
            const QString name = localizedDesktopName(fields);
            launchersById.insert(id, {
                id,
                absolutePath,
                name.isEmpty() ? id : name,
                fields.value(QStringLiteral("Comment")),
                iconName,
                desktopFileOwners.value(absolutePath)
            });
        }
    }

    QHash<QString, QString> iconsByPackage;
    QStringList launcherIds = launchersById.keys();
    launcherIds.sort();
    for (const QString &id : launcherIds) {
        const auto &launcher = launchersById[id];
        if (!launcher.packageOwner.isEmpty() && !launcher.iconName.isEmpty()
            && !iconsByPackage.contains(launcher.packageOwner)) {
            iconsByPackage.insert(launcher.packageOwner, launcher.iconName);
        }
    }

    result.records.reserve(packages.size() + launchersById.size());
    for (const auto &package : packages) {
        const bool hasLauncher = iconsByPackage.contains(package.name);
        SoftwareRecord record;
        record.softwareId = QStringLiteral("pacman:") + package.name;
        record.displayName = package.name;
        record.category = hasLauncher ? QStringLiteral("桌面应用 · pacman") : QStringLiteral("系统软件包");
        record.currentVersion = package.version;
        record.source = QStringLiteral("pacman · 系统级");
        record.instances = QStringLiteral("1 个系统实例");
        record.iconName = iconsByPackage.value(package.name, QStringLiteral("application-x-executable"));
        record.description = package.description;
        record.scope = QStringLiteral("系统级");
        record.detailLine = QStringLiteral("%1 · %2 · %3")
            .arg(package.name, package.architecture.isEmpty() ? QStringLiteral("架构未登记") : package.architecture,
                 package.databasePath);
        result.records.push_back(std::move(record));
    }

    QSet<QString> matchedPackages;
    for (const QString &id : launcherIds) {
        const auto &launcher = launchersById[id];
        if (!launcher.packageOwner.isEmpty() && packages.contains(launcher.packageOwner)) {
            matchedPackages.insert(launcher.packageOwner);
            continue;
        }
        SoftwareRecord record;
        const bool userEntry = launcher.path.startsWith(QDir::homePath() + QLatin1Char('/'));
        record.softwareId = QStringLiteral("desktop:") + launcher.id;
        record.displayName = launcher.name;
        record.category = QStringLiteral("桌面应用入口");
        record.currentVersion = QStringLiteral("未登记");
        record.source = QStringLiteral("XDG Desktop");
        record.instances = QStringLiteral("1 个桌面入口");
        record.iconName = launcher.iconName.isEmpty() ? QStringLiteral("application-x-executable") : launcher.iconName;
        record.description = launcher.description;
        record.scope = userEntry ? QStringLiteral("用户级入口") : QStringLiteral("系统级入口");
        const QString displayPath = userEntry
            ? QStringLiteral("~") + launcher.path.mid(QDir::homePath().size())
            : launcher.path;
        record.detailLine = QStringLiteral("%1 · %2").arg(launcher.id, displayPath);
        result.records.push_back(std::move(record));
    }

    result.packageCount = packages.size();
    result.desktopEntryCount = launchersById.size();
    result.matchedLauncherCount = matchedPackages.size();
    std::stable_sort(result.records.begin(), result.records.end(), [](const auto &left, const auto &right) {
        return QString::localeAwareCompare(left.displayName, right.displayName) < 0;
    });
    result.status = result.sourceErrorCount == 0
        ? QStringLiteral("读取完成")
        : QStringLiteral("部分读取 · %1 项来源错误").arg(result.sourceErrorCount);
    if (!pacmanDirectory.exists())
        result.status = QStringLiteral("pacman 数据库不可用 · 桌面入口已扫描");
    result.durationMs = timer.elapsed();
    return result;
}

class SoftwareModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int recordCount READ recordCount NOTIFY inventoryChanged)
    Q_PROPERTY(int visibleCount READ visibleCount NOTIFY inventoryChanged)
    Q_PROPERTY(int packageCount READ packageCount NOTIFY inventoryChanged)
    Q_PROPERTY(int desktopEntryCount READ desktopEntryCount NOTIFY inventoryChanged)
    Q_PROPERTY(int desktopSoftwareCount READ desktopSoftwareCount NOTIFY inventoryChanged)
    Q_PROPERTY(int matchedLauncherCount READ matchedLauncherCount NOTIFY inventoryChanged)
    Q_PROPERTY(int sourceErrorCount READ sourceErrorCount NOTIFY inventoryChanged)
    Q_PROPERTY(qint64 buildTimeMs READ buildTimeMs NOTIFY inventoryChanged)
    Q_PROPERTY(QString scanStatus READ scanStatus NOTIFY inventoryChanged)
    Q_PROPERTY(bool stressTest READ stressTest CONSTANT)
    Q_PROPERTY(int filterMode READ filterMode NOTIFY inventoryChanged)
    Q_PROPERTY(bool sortDescending READ sortDescending NOTIFY inventoryChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        CategoryRole,
        CurrentVersionRole,
        LatestVersionRole,
        SourceRole,
        InstancesRole,
        StatusRole,
        RiskRole,
        IconNameRole,
        DescriptionRole,
        ScopeRole,
        SoftwareIdRole,
        DetailLineRole
    };

    ~SoftwareModel() override
    {
        if (m_scanThread) {
            m_scanThread->wait();
            delete m_scanThread;
        }
    }

    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : m_visibleRows.size();
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= rowCount())
            return {};
        const auto &record = m_records[m_visibleRows[index.row()]];
        switch (role) {
        case NameRole: return record.displayName;
        case CategoryRole: return record.category;
        case CurrentVersionRole: return record.currentVersion;
        case LatestVersionRole: return record.latestVersion;
        case SourceRole: return record.source;
        case InstancesRole: return record.instances;
        case StatusRole: return record.status;
        case RiskRole: return record.risk;
        case IconNameRole: return record.iconName;
        case DescriptionRole: return record.description;
        case ScopeRole: return record.scope;
        case SoftwareIdRole: return record.softwareId;
        case DetailLineRole: return record.detailLine;
        default: return {};
        }
    }

    QHash<int, QByteArray> roleNames() const override
    {
        return {
            {NameRole, "displayName"}, {CategoryRole, "category"},
            {CurrentVersionRole, "currentVersion"}, {LatestVersionRole, "latestVersion"},
            {SourceRole, "source"}, {InstancesRole, "instances"},
            {StatusRole, "status"}, {RiskRole, "risk"}, {IconNameRole, "iconName"},
            {DescriptionRole, "description"}, {ScopeRole, "scope"},
            {SoftwareIdRole, "softwareId"}, {DetailLineRole, "detailLine"}
        };
    }

    int recordCount() const { return m_records.size(); }
    int visibleCount() const { return m_visibleRows.size(); }
    int packageCount() const { return m_packageCount; }
    int desktopEntryCount() const { return m_desktopEntryCount; }
    int desktopSoftwareCount() const
    {
        return static_cast<int>(std::count_if(m_records.cbegin(), m_records.cend(), [](const auto &record) {
            return recordMatchesFilter(record, 2);
        }));
    }
    int matchedLauncherCount() const { return m_matchedLauncherCount; }
    int sourceErrorCount() const { return m_sourceErrorCount; }
    qint64 buildTimeMs() const { return m_buildTimeMs; }
    QString scanStatus() const { return m_scanStatus; }
    bool stressTest() const { return m_stressTest; }
    int filterMode() const { return m_filterMode; }
    bool sortDescending() const { return m_sortDescending; }

    Q_INVOKABLE void setFilterMode(int mode)
    {
        if (mode < 0 || mode > 2 || mode == m_filterMode)
            return;
        beginResetModel();
        m_filterMode = mode;
        rebuildVisibleRows();
        endResetModel();
        emit inventoryChanged();
    }

    Q_INVOKABLE void toggleSortOrder()
    {
        beginResetModel();
        m_sortDescending = !m_sortDescending;
        rebuildVisibleRows();
        endResetModel();
        emit inventoryChanged();
    }

    void startLocalScan()
    {
        m_scanStatus = QStringLiteral("正在读取本机只读清单");
        emit inventoryChanged();
        m_scanThread = QThread::create([this] {
            InventoryScan result = scanLocalInventory();
            QMetaObject::invokeMethod(this, [this, result = std::move(result)]() mutable {
                beginResetModel();
                m_records = std::move(result.records);
                rebuildVisibleRows();
                m_packageCount = result.packageCount;
                m_desktopEntryCount = result.desktopEntryCount;
                m_matchedLauncherCount = result.matchedLauncherCount;
                m_sourceErrorCount = result.sourceErrorCount;
                m_buildTimeMs = result.durationMs;
                m_scanStatus = std::move(result.status);
                endResetModel();
                emit inventoryChanged();
                qInfo() << "Read-only inventory:" << m_packageCount << "pacman packages," << m_desktopEntryCount
                        << "desktop entries in" << m_buildTimeMs << "ms; errors:" << m_sourceErrorCount;
            }, Qt::QueuedConnection);
        });
        m_scanThread->start();
    }

    void loadStressRecords(int count)
    {
        QElapsedTimer timer;
        timer.start();
        m_stressTest = true;
        beginResetModel();
        m_records.clear();
        m_records.reserve(count);
        for (int i = 0; i < count; ++i) {
            SoftwareRecord record;
            record.softwareId = QStringLiteral("stress:%1").arg(i + 1);
            record.displayName = QStringLiteral("模拟软件 %1").arg(i + 1, 5, 10, QLatin1Char('0'));
            record.category = QStringLiteral("压力测试记录");
            record.currentVersion = QStringLiteral("合成数据");
            record.source = QStringLiteral("显式压力测试");
            record.instances = QStringLiteral("模拟实例");
            record.detailLine = QStringLiteral("此记录仅用于列表性能测试，不代表已安装软件");
            m_records.push_back(std::move(record));
        }
        m_packageCount = 0;
        m_desktopEntryCount = 0;
        m_matchedLauncherCount = 0;
        m_sourceErrorCount = 0;
        m_buildTimeMs = timer.elapsed();
        m_scanStatus = QStringLiteral("显式压力测试模式 · 模拟数据");
        rebuildVisibleRows();
        endResetModel();
        emit inventoryChanged();
    }

    bool selfCheck()
    {
        const bool baseChecks = m_stressTest && recordCount() == 10000
            && recordAt(0).value(QStringLiteral("displayName")).toString() == QStringLiteral("模拟软件 00001")
            && recordAt(0).value(QStringLiteral("status")).toString() == QStringLiteral("未检查")
            && !recordAt(9999).isEmpty() && recordAt(10000).isEmpty();
        SoftwareRecord packageRecord;
        packageRecord.softwareId = QStringLiteral("pacman:bash");
        packageRecord.category = QStringLiteral("系统软件包");
        SoftwareRecord desktopRecord;
        desktopRecord.softwareId = QStringLiteral("desktop:standalone");
        desktopRecord.category = QStringLiteral("桌面应用入口");
        SoftwareRecord packagedDesktopRecord;
        packagedDesktopRecord.softwareId = QStringLiteral("pacman:editor");
        packagedDesktopRecord.category = QStringLiteral("桌面应用 · pacman");
        const bool filterChecks = recordMatchesFilter(packageRecord, 1)
            && !recordMatchesFilter(desktopRecord, 1)
            && recordMatchesFilter(desktopRecord, 2)
            && recordMatchesFilter(packagedDesktopRecord, 2);

        setFilterMode(1);
        const bool packageFilterResetsEmptyStressList = visibleCount() == 0;
        setFilterMode(2);
        const bool desktopFilterResetsEmptyStressList = visibleCount() == 0;
        setFilterMode(0);
        toggleSortOrder();
        const bool descendingSortWorks = recordAt(0).value(QStringLiteral("displayName")).toString()
            == QStringLiteral("模拟软件 10000");
        toggleSortOrder();
        return baseChecks && filterChecks && packageFilterResetsEmptyStressList
            && desktopFilterResetsEmptyStressList && descendingSortWorks
            && filterMode() == 0 && !sortDescending() && visibleCount() == 10000;
    }

    Q_INVOKABLE QVariantMap recordAt(int row) const
    {
        if (row < 0 || row >= rowCount())
            return {};
        const auto &record = m_records[m_visibleRows[row]];
        return {
            {QStringLiteral("softwareId"), record.softwareId},
            {QStringLiteral("displayName"), record.displayName},
            {QStringLiteral("category"), record.category},
            {QStringLiteral("currentVersion"), record.currentVersion},
            {QStringLiteral("latestVersion"), record.latestVersion},
            {QStringLiteral("source"), record.source},
            {QStringLiteral("instances"), record.instances},
            {QStringLiteral("status"), record.status},
            {QStringLiteral("risk"), record.risk},
            {QStringLiteral("iconName"), record.iconName},
            {QStringLiteral("description"), record.description},
            {QStringLiteral("scope"), record.scope},
            {QStringLiteral("detailLine"), record.detailLine}
        };
    }

signals:
    void inventoryChanged();

private:
    void rebuildVisibleRows()
    {
        m_visibleRows.clear();
        m_visibleRows.reserve(m_records.size());
        for (qsizetype i = 0; i < m_records.size(); ++i) {
            if (recordMatchesFilter(m_records[i], m_filterMode))
                m_visibleRows.push_back(static_cast<int>(i));
        }
        if (m_sortDescending)
            std::reverse(m_visibleRows.begin(), m_visibleRows.end());
    }

    QVector<SoftwareRecord> m_records;
    QVector<int> m_visibleRows;
    QThread *m_scanThread = nullptr;
    int m_packageCount = 0;
    int m_desktopEntryCount = 0;
    int m_matchedLauncherCount = 0;
    int m_sourceErrorCount = 0;
    qint64 m_buildTimeMs = 0;
    QString m_scanStatus = QStringLiteral("等待扫描");
    bool m_stressTest = false;
    int m_filterMode = 0;
    bool m_sortDescending = false;
};

class ThemeIconProvider final : public QQuickImageProvider {
public:
    ThemeIconProvider() : QQuickImageProvider(QQuickImageProvider::Pixmap) {}

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override
    {
        const QString iconName = QUrl::fromPercentEncoding(id.toUtf8());
        const int dimension = requestedSize.isEmpty() ? 48 : std::clamp(qMax(requestedSize.width(), requestedSize.height()), 16, 192);
        QIcon icon = QIcon::fromTheme(iconName);
        if (icon.isNull())
            icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
        QPixmap pixmap = icon.pixmap(dimension, dimension);
        if (pixmap.isNull()) {
            pixmap = QPixmap(dimension, dimension);
            pixmap.fill(Qt::transparent);
            QPainter painter(&pixmap);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(QColor(QStringLiteral("#7183ad")), qMax(1, dimension / 24)));
            painter.setBrush(QColor(QStringLiteral("#e6edfb")));
            painter.drawRoundedRect(QRectF(dimension * 0.18, dimension * 0.12, dimension * 0.64, dimension * 0.76), dimension * 0.09, dimension * 0.09);
            painter.drawLine(QPointF(dimension * 0.32, dimension * 0.39), QPointF(dimension * 0.68, dimension * 0.39));
            painter.drawLine(QPointF(dimension * 0.32, dimension * 0.57), QPointF(dimension * 0.59, dimension * 0.57));
        }
        if (size)
            *size = pixmap.size();
        return pixmap;
    }
};

static qint64 processCpuTimeNs()
{
    timespec value{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &value) != 0)
        return 0;
    return static_cast<qint64>(value.tv_sec) * 1000000000LL + value.tv_nsec;
}

static qint64 residentMemoryKiB()
{
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) != 0)
        return -1;
    return usage.ru_maxrss;
}

class RuntimeMetrics final : public QObject {
public:
    RuntimeMetrics(const SoftwareModel &model, QString metricsPath, QString capturePath,
                   QSize requestedSize, int durationSeconds, bool exitWhenDone,
                   QObject *parent = nullptr)
        : QObject(parent),
          m_model(model),
          m_metricsPath(std::move(metricsPath)),
          m_capturePath(std::move(capturePath)),
          m_requestedSize(requestedSize),
          m_durationSeconds(durationSeconds),
          m_exitWhenDone(exitWhenDone)
    {
    }

    void attach(QQuickWindow *window)
    {
        m_window = window;
        m_clock.start();
        m_cpuStart = processCpuTimeNs();
        auto recordGeometry = [this] {
            if (!m_window)
                return;
            m_windowGeometryEvents.append(QJsonObject{
                {QStringLiteral("elapsed_ms"), m_clock.elapsed()},
                {QStringLiteral("x"), m_window->x()},
                {QStringLiteral("y"), m_window->y()},
                {QStringLiteral("width"), m_window->width()},
                {QStringLiteral("height"), m_window->height()},
                {QStringLiteral("visible"), m_window->isVisible()},
                {QStringLiteral("exposed"), m_window->isExposed()}
            });
        };
        recordGeometry();
        QObject::connect(window, &QWindow::widthChanged, this, [recordGeometry](int) { recordGeometry(); });
        QObject::connect(window, &QWindow::heightChanged, this, [recordGeometry](int) { recordGeometry(); });
        QObject::connect(window, &QWindow::xChanged, this, [recordGeometry](int) { recordGeometry(); });
        QObject::connect(window, &QWindow::yChanged, this, [recordGeometry](int) { recordGeometry(); });
        QObject::connect(window, &QQuickWindow::frameSwapped, this, [this] {
            const qint64 nowNs = m_clock.nsecsElapsed();
            if (m_lastFrameNs >= 0)
                m_frameIntervalsNs.push_back(nowNs - m_lastFrameNs);
            m_frameTimestampsNs.push_back(nowNs);
            m_lastFrameNs = nowNs;
        });

        if (!m_capturePath.isEmpty()) {
            QTimer::singleShot(1800, this, [this] {
                captureWindowWhenReady();
            });
        }

        if (!m_metricsPath.isEmpty() || m_exitWhenDone) {
            QTimer::singleShot(m_durationSeconds * 1000, this, [this] {
                writeMetrics();
                if (m_exitWhenDone)
                    QCoreApplication::quit();
            });
        }
    }

private:
    void captureWindowWhenReady()
    {
        if (!m_window)
            return;
        if (!m_model.stressTest() && m_model.scanStatus() == QStringLiteral("正在读取本机只读清单")
            && m_clock.elapsed() < 15000) {
            QTimer::singleShot(250, this, [this] { captureWindowWhenReady(); });
            return;
        }
        QDir().mkpath(QFileInfo(m_capturePath).absolutePath());
        m_captureStartNs = m_clock.nsecsElapsed();
        const QImage image = m_window->grabWindow();
        const bool saved = !image.isNull() && image.save(m_capturePath);
        m_captureEndNs = m_clock.nsecsElapsed();
        if (!saved) {
            qWarning() << "Screenshot capture failed:" << m_capturePath;
            return;
        }
        m_capturePixelSize = image.size();
        qInfo() << "Screenshot saved:" << m_capturePath << image.size();
    }

    void writeMetrics()
    {
        if (m_metricsPath.isEmpty())
            return;
        QDir().mkpath(QFileInfo(m_metricsPath).absolutePath());
        QVector<double> intervalsMs;
        intervalsMs.reserve(m_frameIntervalsNs.size());
        QJsonArray frameSamples;
        for (qsizetype i = 0; i < m_frameIntervalsNs.size(); ++i) {
            const double intervalMs = static_cast<double>(m_frameIntervalsNs[i]) / 1000000.0;
            intervalsMs.push_back(intervalMs);
            frameSamples.append(QJsonObject{
                {QStringLiteral("elapsed_ns"), m_frameTimestampsNs.value(i + 1)},
                {QStringLiteral("interval_ns"), m_frameIntervalsNs[i]}
            });
        }
        QVector<double> sortedIntervalsMs = intervalsMs;
        std::sort(sortedIntervalsMs.begin(), sortedIntervalsMs.end());
        const qint64 elapsedMs = std::max<qint64>(1, m_clock.elapsed());
        const qint64 cpuDeltaNs = std::max<qint64>(0, processCpuTimeNs() - m_cpuStart);
        const qsizetype p95Index = sortedIntervalsMs.isEmpty()
            ? 0
            : std::min<qsizetype>(sortedIntervalsMs.size() - 1, static_cast<qsizetype>(sortedIntervalsMs.size() * 0.95));
        const qsizetype p99Index = sortedIntervalsMs.isEmpty()
            ? 0
            : std::min<qsizetype>(sortedIntervalsMs.size() - 1, static_cast<qsizetype>(sortedIntervalsMs.size() * 0.99));
        const double fps = intervalsMs.isEmpty() ? 0.0 : intervalsMs.size() * 1000.0 / elapsedMs;
        const bool frameSampleIncludesCapture = m_captureStartNs >= 0;
        const bool frameSampleValid = intervalsMs.size() >= 30
            && !(m_window && m_window->property("reducedMotion").toBool())
            && !frameSampleIncludesCapture;
        const QScreen *screen = m_window ? m_window->screen() : nullptr;
        const QRect screenGeometry = screen ? screen->geometry() : QRect();
        const QRect availableGeometry = screen ? screen->availableGeometry() : QRect();
        const QSize actualWindowSize = m_window ? m_window->size() : QSize();
        const QQuickItem *contentItem = m_window ? m_window->contentItem() : nullptr;
        const QSizeF contentItemSize = contentItem ? QSizeF(contentItem->width(), contentItem->height()) : QSizeF();

        QJsonObject report{
            {QStringLiteral("qt_platform"), QGuiApplication::platformName()},
            {QStringLiteral("requested_window_size_logical"), QJsonObject{
                {QStringLiteral("width"), m_requestedSize.width()},
                {QStringLiteral("height"), m_requestedSize.height()}
            }},
            {QStringLiteral("actual_window_size_logical"), QJsonObject{
                {QStringLiteral("width"), actualWindowSize.width()},
                {QStringLiteral("height"), actualWindowSize.height()}
            }},
            {QStringLiteral("window_geometry_events"), m_windowGeometryEvents},
            {QStringLiteral("window_is_visible"), m_window && m_window->isVisible()},
            {QStringLiteral("window_is_exposed"), m_window && m_window->isExposed()},
            {QStringLiteral("qml_window_size_logical"), QJsonObject{
                {QStringLiteral("width"), m_window ? m_window->property("width").toInt() : 0},
                {QStringLiteral("height"), m_window ? m_window->property("height").toInt() : 0}
            }},
            {QStringLiteral("quick_content_item_size_logical"), QJsonObject{
                {QStringLiteral("width"), contentItemSize.width()},
                {QStringLiteral("height"), contentItemSize.height()}
            }},
            {QStringLiteral("compact_navigation"), m_window && m_window->property("compactNav").toBool()},
            {QStringLiteral("screen_geometry_logical"), QJsonObject{
                {QStringLiteral("x"), screenGeometry.x()},
                {QStringLiteral("y"), screenGeometry.y()},
                {QStringLiteral("width"), screenGeometry.width()},
                {QStringLiteral("height"), screenGeometry.height()}
            }},
            {QStringLiteral("screen_available_geometry_logical"), QJsonObject{
                {QStringLiteral("x"), availableGeometry.x()},
                {QStringLiteral("y"), availableGeometry.y()},
                {QStringLiteral("width"), availableGeometry.width()},
                {QStringLiteral("height"), availableGeometry.height()}
            }},
            {QStringLiteral("window_device_pixel_ratio"), m_window ? m_window->devicePixelRatio() : 0.0},
            {QStringLiteral("capture_size_pixels"), QJsonObject{
                {QStringLiteral("width"), m_capturePixelSize.width()},
                {QStringLiteral("height"), m_capturePixelSize.height()}
            }},
            {QStringLiteral("records"), m_model.recordCount()},
            {QStringLiteral("model_build_ms"), m_model.buildTimeMs()},
            {QStringLiteral("pacman_package_count"), m_model.packageCount()},
            {QStringLiteral("desktop_entry_count"), m_model.desktopEntryCount()},
            {QStringLiteral("matched_launcher_count"), m_model.matchedLauncherCount()},
            {QStringLiteral("source_error_count"), m_model.sourceErrorCount()},
            {QStringLiteral("inventory_status"), m_model.scanStatus()},
            {QStringLiteral("duration_seconds"), elapsedMs / 1000.0},
            {QStringLiteral("frame_swaps"), intervalsMs.size()},
            {QStringLiteral("frame_sample_valid"), frameSampleValid},
            {QStringLiteral("frame_sample_includes_capture_attempt"), frameSampleIncludesCapture},
            {QStringLiteral("average_fps"), frameSampleValid ? QJsonValue(fps) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("frame_interval_p95_ms"), frameSampleValid ? QJsonValue(sortedIntervalsMs[p95Index]) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("frame_interval_p99_ms"), frameSampleValid ? QJsonValue(sortedIntervalsMs[p99Index]) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("frame_interval_max_ms"), frameSampleValid ? QJsonValue(sortedIntervalsMs.back()) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("frame_interval_samples"), frameSamples},
            {QStringLiteral("capture_start_elapsed_ns"), m_captureStartNs >= 0 ? QJsonValue(m_captureStartNs) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("capture_end_elapsed_ns"), m_captureEndNs >= 0 ? QJsonValue(m_captureEndNs) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("process_cpu_percent_one_core"), cpuDeltaNs * 100.0 / (elapsedMs * 1000000.0)},
            {QStringLiteral("peak_resident_memory_kib"), residentMemoryKiB()},
            {QStringLiteral("reduced_motion"), m_window && m_window->property("reducedMotion").toBool()},
            {QStringLiteral("animation_active"), m_window && m_window->property("sceneRunning").toBool()},
            {QStringLiteral("compare_mode"), m_window && m_window->property("compareMode").toBool()},
            {QStringLiteral("stress_scroll"), m_window && m_window->property("stressEnabled").toBool()},
            {QStringLiteral("stress_scroll_animation_active"), m_window && m_window->property("stressScrollRunning").toBool()}
        };

        QSaveFile file(m_metricsPath);
        if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(report).toJson(QJsonDocument::Indented)) < 0 || !file.commit()) {
            qWarning() << "Metrics write failed:" << m_metricsPath;
            return;
        }
        qInfo().noquote() << "Metrics saved:" << m_metricsPath;
        qInfo().noquote() << QJsonDocument(report).toJson(QJsonDocument::Compact);
    }

    const SoftwareModel &m_model;
    QString m_metricsPath;
    QString m_capturePath;
    QSize m_requestedSize;
    QSize m_capturePixelSize;
    QJsonArray m_windowGeometryEvents;
    int m_durationSeconds = 10;
    bool m_exitWhenDone = false;
    QQuickWindow *m_window = nullptr;
    QElapsedTimer m_clock;
    qint64 m_lastFrameNs = -1;
    qint64 m_cpuStart = 0;
    qint64 m_captureStartNs = -1;
    qint64 m_captureEndNs = -1;
    QVector<qint64> m_frameIntervalsNs;
    QVector<qint64> m_frameTimestampsNs;
};

int main(int argc, char *argv[])
{
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QGuiApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("gui-qtquick-poc"));

    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption sizeOption(QStringList{QStringLiteral("s"), QStringLiteral("size")},
        QStringLiteral("Window size in logical pixels, WIDTHxHEIGHT."), QStringLiteral("size"));
    const QCommandLineOption fixedSizeHintsOption(QStringLiteral("fixed-size-hints"),
        QStringLiteral("Set min/max size hints to --size for compositor geometry diagnostics."));
    const QCommandLineOption captureOption(QStringLiteral("capture"),
        QStringLiteral("Save a screenshot of the application window."), QStringLiteral("path"));
    const QCommandLineOption metricsOption(QStringLiteral("metrics"),
        QStringLiteral("Write runtime measurements after the selected duration."), QStringLiteral("path"));
    const QCommandLineOption durationOption(QStringLiteral("duration"),
        QStringLiteral("Measurement duration in seconds."), QStringLiteral("seconds"), QStringLiteral("12"));
    const QCommandLineOption stressTestOption(QStringLiteral("stress-test"),
        QStringLiteral("Use synthetic records for an explicit list performance test."));
    const QCommandLineOption recordsOption(QStringLiteral("records"),
        QStringLiteral("Synthetic record count for --stress-test (1..1000000)."), QStringLiteral("count"), QStringLiteral("10000"));
    const QCommandLineOption stressOption(QStringLiteral("stress-scroll"),
        QStringLiteral("Animate list scrolling; requires --stress-test."));
    const QCommandLineOption reducedMotionOption(QStringLiteral("reduced-motion"),
        QStringLiteral("Disable background and transition animation for a still capture."));
    const QCommandLineOption noBackdropBlurOption(QStringLiteral("no-backdrop-blur"),
        QStringLiteral("Disable panel backdrop blur for controlled performance measurements."));
    const QCommandLineOption exitOption(QStringLiteral("exit-after-metrics"),
        QStringLiteral("Exit after the selected capture/measurement duration."));
    const QCommandLineOption selfTestOption(QStringLiteral("self-test"),
        QStringLiteral("Check the synthetic model bounds and sample rows, then exit."));
    const QCommandLineOption compareModeOption(QStringList{QStringLiteral("compare-mode")},
        QStringLiteral("Start with the DET3/CMP3 instance comparison view."));
    const QCommandLineOption referencePreviewOption(QStringLiteral("reference-preview"),
        QStringLiteral("Show the flattened approved reference image instead of the interactive application."));
    parser.addOptions({sizeOption, fixedSizeHintsOption, captureOption, metricsOption, durationOption, stressTestOption, recordsOption,
                       stressOption, reducedMotionOption, noBackdropBlurOption, exitOption, selfTestOption, compareModeOption,
                       referencePreviewOption});
    parser.process(app);

    SoftwareModel softwareModel;
    if (parser.isSet(selfTestOption)) {
        softwareModel.loadStressRecords(10000);
        qInfo() << (softwareModel.selfCheck() ? "Model self-check passed" : "Model self-check failed");
        return softwareModel.selfCheck() ? 0 : 1;
    }

    if (parser.isSet(stressOption) && !parser.isSet(stressTestOption)) {
        qCritical() << "--stress-scroll requires --stress-test; normal startup never uses synthetic rows.";
        return 2;
    }
    if (parser.isSet(recordsOption) && !parser.isSet(stressTestOption)) {
        qCritical() << "--records requires --stress-test; normal startup uses the local inventory.";
        return 2;
    }
    bool recordCountOk = false;
    const int syntheticRecordCount = parser.value(recordsOption).toInt(&recordCountOk);
    if (parser.isSet(stressTestOption) && (!recordCountOk || syntheticRecordCount < 1 || syntheticRecordCount > 1000000)) {
        qCritical() << "--records must be an integer from 1 to 1000000.";
        return 2;
    }
    if (parser.isSet(stressTestOption))
        softwareModel.loadStressRecords(syntheticRecordCount);
    else if (!parser.isSet(referencePreviewOption))
        softwareModel.startLocalScan();

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("softwareModel"), &softwareModel);
    engine.rootContext()->setContextProperty(QStringLiteral("appStressMode"), parser.isSet(stressTestOption));
    engine.rootContext()->setContextProperty(QStringLiteral("appStressScroll"), parser.isSet(stressOption));
    engine.rootContext()->setContextProperty(QStringLiteral("appReducedMotion"), parser.isSet(reducedMotionOption));
    engine.rootContext()->setContextProperty(QStringLiteral("appBackdropBlurEnabled"), !parser.isSet(noBackdropBlurOption));
    engine.rootContext()->setContextProperty(QStringLiteral("appCompareMode"), parser.isSet(compareModeOption));
    engine.rootContext()->setContextProperty(QStringLiteral("appReferencePreview"), parser.isSet(referencePreviewOption));
    const QString assetPath = QDir(QStringLiteral(COSMOS_WORKSPACE_ROOT)).filePath(
        QStringLiteral("Linux全生态版本管理中心_定稿视觉素材库_V3.0"));
    engine.rootContext()->setContextProperty(QStringLiteral("assetRoot"),
        QUrl::fromLocalFile(assetPath + QLatin1Char('/')).toString());
    engine.addImageProvider(QStringLiteral("theme-icons"), new ThemeIconProvider);
    engine.load(QUrl::fromLocalFile(QStringLiteral(GUI_POC_SOURCE_DIR) + QStringLiteral("/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (!window)
        return 1;

    const QStringList sizeParts = parser.value(sizeOption).split(QLatin1Char('x'));
    QSize requestedSize = window->size();
    if (sizeParts.size() == 2) {
        bool widthOk = false;
        bool heightOk = false;
        const int requestedWidth = sizeParts[0].toInt(&widthOk);
        const int requestedHeight = sizeParts[1].toInt(&heightOk);
        if (widthOk && heightOk && requestedWidth > 0 && requestedHeight > 0) {
            requestedSize = QSize(requestedWidth, requestedHeight);
            window->resize(requestedSize);
        }
    }
    if (parser.isSet(fixedSizeHintsOption)) {
        window->setMinimumSize(requestedSize);
        window->setMaximumSize(requestedSize);
    }

    qInfo() << (softwareModel.stressTest() ? "Explicit stress records:" : "Local inventory scan started; rows:")
            << softwareModel.recordCount() << "model build/scan ms:" << softwareModel.buildTimeMs();

    if (parser.isSet(metricsOption) || parser.isSet(captureOption)) {
        bool ok = false;
        const int seconds = std::clamp(parser.value(durationOption).toInt(&ok), 3, 300);
        auto *metrics = new RuntimeMetrics(softwareModel, parser.value(metricsOption), parser.value(captureOption),
                                           requestedSize, ok ? seconds : 12, parser.isSet(exitOption), &app);
        metrics->attach(window);
    }

    window->show();
    return app.exec();
}

#include "main.moc"
