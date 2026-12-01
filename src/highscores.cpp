#include "highscores.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVariantMap>
#include <algorithm>

HighScoreStore::HighScoreStore(const QString &filePath)
    : m_filePath(filePath.isEmpty()
                     ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/highscores.json"
                     : filePath) {
    load();
}

QString HighScoreStore::sanitizeInitials(const QString &raw) {
    QString clean;
    for (const QChar ch : raw.toUpper()) {
        if (ch.isLetterOrNumber()) {
            clean.append(ch);
            if (clean.size() == 3)
                break;
        }
    }
    return clean.isEmpty() ? QStringLiteral("AAA") : clean;
}

void HighScoreStore::seedDefaults() {
    m_entries = {
        {"DOC", 1210000, 2, 5, "1985-10-26"},
        {"MTY", 880000, 1, 5, "1985-10-26"},
        {"CYB", 550000, 1, 4, "1955-11-12"},
        {"FLX", 320000, 1, 3, "1955-11-05"},
        {"BIF", 180000, 1, 2, "1955-11-05"},
    };
}

void HighScoreStore::load() {
    QFile file(m_filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        seedDefaults();
        return;
    }

    const auto doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray()) {
        seedDefaults();
        return;
    }

    m_entries.clear();
    for (const auto &value : doc.array()) {
        const auto obj = value.toObject();
        HighScoreEntry entry;
        entry.initials = sanitizeInitials(obj.value("initials").toString());
        entry.score = static_cast<long long>(obj.value("score").toDouble(0));
        entry.loop = qMax(1, obj.value("loop").toInt(1));
        entry.chapter = qBound(1, obj.value("chapter").toInt(1), 5);
        entry.date = obj.value("date").toString();
        if (entry.score > 0)
            m_entries.append(entry);
    }

    if (m_entries.isEmpty()) {
        seedDefaults();
        return;
    }

    std::stable_sort(m_entries.begin(), m_entries.end(),
                     [](const HighScoreEntry &a, const HighScoreEntry &b) { return a.score > b.score; });
    if (m_entries.size() > MaxEntries)
        m_entries.resize(MaxEntries);
}

bool HighScoreStore::save() const {
    const QFileInfo info(m_filePath);
    if (!QDir().mkpath(info.absolutePath()))
        return false;

    QJsonArray array;
    for (const auto &entry : m_entries) {
        QJsonObject obj;
        obj.insert("initials", entry.initials);
        obj.insert("score", static_cast<double>(entry.score));
        obj.insert("loop", entry.loop);
        obj.insert("chapter", entry.chapter);
        obj.insert("date", entry.date);
        array.append(obj);
    }

    // QSaveFile writes to a temporary file alongside the target and renames it
    // atomically on commit, keeping existing records intact on failure.
    QSaveFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(array).toJson(QJsonDocument::Indented));
    return file.commit();
}

long long HighScoreStore::topScore() const {
    return m_entries.isEmpty() ? 0 : m_entries.first().score;
}

bool HighScoreStore::qualifies(long long score) const {
    if (score <= 0)
        return false;
    if (m_entries.size() < MaxEntries)
        return true;
    return score > m_entries.last().score;
}

int HighScoreStore::record(const QString &initials, long long score, int loop, int chapter, const QString &date) {
    if (!qualifies(score))
        return -1;

    HighScoreEntry entry;
    entry.initials = sanitizeInitials(initials);
    entry.score = score;
    entry.loop = qMax(1, loop);
    entry.chapter = qBound(1, chapter, 5);
    entry.date = date.isEmpty() ? QDate::currentDate().toString(Qt::ISODate) : date;

    int insertIndex = m_entries.size();
    for (int i = 0; i < m_entries.size(); ++i) {
        if (score > m_entries[i].score) {
            insertIndex = i;
            break;
        }
    }
    m_entries.insert(insertIndex, entry);
    if (m_entries.size() > MaxEntries)
        m_entries.resize(MaxEntries);
    save();
    return insertIndex;
}

QVariantList HighScoreStore::toVariantList() const {
    QVariantList list;
    list.reserve(m_entries.size());
    for (int i = 0; i < m_entries.size(); ++i) {
        const auto &e = m_entries[i];
        QVariantMap map;
        map.insert("rank", i + 1);
        map.insert("initials", e.initials);
        map.insert("score", static_cast<double>(e.score));
        map.insert("loop", e.loop);
        map.insert("chapter", e.chapter);
        map.insert("date", e.date);
        list.append(map);
    }
    return list;
}
