#ifndef STORAGE_CASESTORE_H
#define STORAGE_CASESTORE_H

#include <QByteArray>
#include <QString>
#include <QVector>

#include <functional>

#include "core/models.h"
#include "io/binarycodec.h"

namespace game {

class CaseStore
{
public:
    static constexpr int defaultPageSize = 20;
    static constexpr quint32 kMaxSupportedRecordCount = 1000;
    static constexpr qint64 kMaxPlainPayloadBytes = static_cast<qint64>(BinaryLayout::headerSize)
        + static_cast<qint64>(kMaxSupportedRecordCount) * BinaryLayout::recordSize;
    static constexpr qint64 kMaxEncryptedFileBytes = kMaxPlainPayloadBytes + 46;

    static QString defaultPath();
    static const QByteArray &emptyKey();

    explicit CaseStore(QString filePath = defaultPath(), const QByteArray *dataKey = nullptr);
    CaseStore(QString, QByteArray &&) = delete;

    QString filePath() const;
    bool exists() const;
    bool hasDataKey() const;

    bool initializeEmpty(QString *error = nullptr) const;
    bool validateStructure(QString *error = nullptr) const;
    bool readHeader(FileHeader *header, QString *error = nullptr) const;
    bool countRecords(quint32 *count, QString *error = nullptr) const;

    bool listPage(int pageNumber, int pageSize, QVector<CaseRecord> *records, QString *error = nullptr) const;
    bool forEachRecord(const std::function<bool(const CaseRecord &record, quint32 index)> &callback, QString *error = nullptr) const;
    bool findByKey(const QString &key, CaseRecord *record, QString *error = nullptr) const;

    bool add(const CaseRecord &record, QString *error = nullptr) const;
    bool update(const CaseRecord &record, QString *error = nullptr) const;
    bool updateProgress(const QString &key, const Progress &progress, QString *error = nullptr) const;
    bool remove(const QString &key, QString *error = nullptr) const;

    bool migrateLegacyPlaintextToEncrypted(QString *error = nullptr) const;
    bool migrateToCurrentFormat(QString *error = nullptr) const;
    bool isEncrypted(QString *error = nullptr) const;

private:
    QString m_filePath;
    const QByteArray *m_dataKey = nullptr;
};
} // namespace game

#endif // STORAGE_CASESTORE_H