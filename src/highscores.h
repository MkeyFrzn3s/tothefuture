#pragma once

#include <QString>
#include <QVariantList>
#include <QVector>

struct HighScoreEntry {
    QString initials;
    long long score = 0;
    int loop = 1;
    int chapter = 1;
    QString date;
};

// Persists the top-10 arcade leaderboard using atomic file replacement so a
// crash mid-save can never corrupt the player's records.
class HighScoreStore {
public:
    static constexpr int MaxEntries = 10;

    explicit HighScoreStore(const QString &filePath = {});

    QVector<HighScoreEntry> entries() const { return m_entries; }
    QVariantList toVariantList() const;
    long long topScore() const;
    bool qualifies(long long score) const;

    int record(const QString &initials, long long score, int loop, int chapter, const QString &date = {});
    bool save() const;
    QString filePath() const { return m_filePath; }

    static QString sanitizeInitials(const QString &raw);

private:
    void load();
    void seedDefaults();

    QString m_filePath;
    QVector<HighScoreEntry> m_entries;
};
