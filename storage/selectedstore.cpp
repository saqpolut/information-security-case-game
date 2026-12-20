#include "selectedstore.h"

#include "storage/casestore.h"

#include "io/binarycodec.h"
#include "security/dataprotection.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QSaveFile>

#include <limits>

namespace game{

namespace{

bool fail(QString *error, const QString &message){
    if (error){
        *error = message;
    }
    return false;
}

bool matchesSelectionCondition(const CaseRecord &record){
    return record.progress.attempts == 0 || record.progress.bestPercent < 60;
}

QString fileTooLargeError(qint64 actual, qint64 limit){
    return QStringLiteral("файл базы превышает допустимый размер (%1 байт, лимит %2 байт)").arg(actual).arg(limit);
}

bool checkCaseFileSize(const QFile &file, QString *error){
    const qint64 size = file.size();
    if (size > CaseStore::kMaxEncryptedFileBytes){
        return fail(error, fileTooLargeError(size, CaseStore::kMaxEncryptedFileBytes));
    }
    return true;
}

bool readWholeFile(const QString &path, QByteArray *data, QString *error){
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)){
        return fail(error, QStringLiteral("не удалось открыть файл базы для чтения"));
    }
    if (!checkCaseFileSize(file, error)){
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError){
        return fail(error, QStringLiteral("не удалось прочитать файл базы"));
    }
    if (data){
        *data = bytes;
    }
    return true;
}

QByteArray aadForPath(const QString &path){
    return QByteArray("IBCASE:") + QFileInfo(path).fileName().toUtf8();
}

bool decodePlainPayload(const QByteArray &payload, FileHeader *header, QVector<CaseRecord> *records, QString *error){
    if (payload.size() < BinaryLayout::headerSize){
        return fail(error, QStringLiteral("заголовок файла обрезан"));
    }
    FileHeader h;
    if (!decodeHeader(payload.left(BinaryLayout::headerSize), &h, error)){
        return false;
    }
    if (h.recordCount > CaseStore::kMaxSupportedRecordCount){
        return fail(error, QStringLiteral("файл базы превышает допустимый лимит записей (%1, максимум %2)").arg(h.recordCount).arg(CaseStore::kMaxSupportedRecordCount));
    }
    const int recSize = BinaryLayout::recordSize;
    const qint64 expectedSize = static_cast<qint64>(BinaryLayout::headerSize) + static_cast<qint64>(h.recordCount) * BinaryLayout::recordSize;
    const qint64 maxPlain = static_cast<qint64>(BinaryLayout::headerSize) + static_cast<qint64>(CaseStore::kMaxSupportedRecordCount) * BinaryLayout::recordSize;
    if (expectedSize > maxPlain){
        return fail(error, fileTooLargeError(expectedSize, maxPlain));
    }
    if (payload.size() != expectedSize){
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }
    QVector<CaseRecord> out;
    out.reserve(static_cast<int>(h.recordCount));
    for (quint32 i = 0; i < h.recordCount; ++i){
        const int offset = BinaryLayout::headerSize + static_cast<int>(i) * recSize;
        const QByteArray raw = payload.mid(offset, recSize);
        CaseRecord rec;
        QString localError;
        if (!decodeRecord(raw, &rec, &localError)){
            return fail(error, QStringLiteral("запись %1: %2").arg(i).arg(localError));
        }
        out.append(rec);
    }
    if (header) *header = h;
    if (records) *records = out;
    return true;
}

bool loadStorePayload(const QString &path, const QByteArray &key, FileHeader *header, QVector<CaseRecord> *records, bool *encrypted, QString *error){
    QByteArray fileData;
    if (!readWholeFile(path, &fileData, error)){
        return false;
    }
    if (DataProtection::isEncryptedContainer(fileData)){
        if (key.isEmpty()){
            return fail(error, QStringLiteral("файл базы зашифрован: выполните вход для доступа"));
        }
        QByteArray plain;
        if (!DataProtection::decrypt(fileData, key, aadForPath(path), &plain, error)){
            return false;
        }
        if (encrypted) *encrypted = true;
        return decodePlainPayload(plain, header, records, error);
    }
    if (encrypted) *encrypted = false;
    return decodePlainPayload(fileData, header, records, error);
}

bool writeStorePayload(const QString &path, const QByteArray &plainPayload, const QByteArray &key, bool encrypt, QString *error){
    QByteArray toWrite = plainPayload;
    if (encrypt){
        if (key.isEmpty()){
            return fail(error, QStringLiteral("для записи защищённого файла требуется ключ"));
        }
        toWrite = DataProtection::encrypt(plainPayload, key, aadForPath(path), error);
        if (toWrite.isEmpty()){
            return false;
        }
    }
    QString dirError;
    if (!ensurePrivateParentDirectory(path, &dirError)){
        return fail(error, dirError);
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)){
        return fail(error, QStringLiteral("не удалось открыть временный файл для записи"));
    }
    QString permError;
    if (!ensurePrivatePermissionsForSaveFile(out, &permError)){
        out.cancelWriting();
        return fail(error, permError.isEmpty()
                     ? QStringLiteral("не удалось установить права доступа к временному файлу данных")
                     : permError);
    }
    if (out.write(toWrite) != toWrite.size()){
        out.cancelWriting();
        return fail(error, QStringLiteral("ошибка записи во временный файл"));
    }
    if (!out.commit()){
        return fail(error, QStringLiteral("не удалось зафиксировать запись файла базы"));
    }
    permError.clear();
    if (!ensurePrivateFilePermissions(path, &permError)){
        if (error){
            *error = QStringLiteral("Данные сохранены, но не удалось проверить/установить права доступа к файлу: %1").arg(permError);
        }
        return true;
    }
    if (error){
        error->clear();
    }
    return true;
}

QByteArray buildPlainPayload(const FileHeader &header, const QVector<CaseRecord> &records, QString *error)
{
    FileHeader outHeader = header;
    outHeader.version = BinaryLayout::formatVersion;
    outHeader.recordCount = static_cast<quint32>(records.size());
    const QByteArray headerBytes = encodeHeader(outHeader, error);
    if (headerBytes.isEmpty()){
        return {};
    }
    QByteArray payload;
    payload.reserve(headerBytes.size() + records.size() * BinaryLayout::recordSize);
    payload.append(headerBytes);
    for (const CaseRecord &record : records){
        const QByteArray encoded = encodeRecord(record, error);
        if (encoded.isEmpty()){
            return {};
        }
        payload.append(encoded);
    }
    return payload;
}

} // namespace

QString SelectedStore::defaultPath(){
    return QDir::current().filePath(QStringLiteral("selected_cases.bin"));
}

SelectedStore::SelectedStore(QString primaryPath, QString selectedPath, const QByteArray *dataKey)
    : m_primaryPath(std::move(primaryPath))
    , m_selectedPath(std::move(selectedPath))
    , m_dataKey(dataKey){}

QString SelectedStore::primaryPath() const{
    return m_primaryPath;
}

QString SelectedStore::selectedPath() const{
    return m_selectedPath;
}

bool SelectedStore::hasDataKey() const{
    return m_dataKey && !m_dataKey->isEmpty();
}

bool SelectedStore::rebuild(QString *error) const{
    FileHeader primaryHeader;
    QVector<CaseRecord> primaryRecords;
    bool primaryEncrypted = false;
    if (!loadStorePayload(m_primaryPath, (m_dataKey ? *m_dataKey : CaseStore::emptyKey()), &primaryHeader, &primaryRecords, &primaryEncrypted, error)){
        return false;
    }

    QVector<CaseRecord> selected;
    selected.reserve(primaryRecords.size());
    for (const CaseRecord &record : primaryRecords){
        if (matchesSelectionCondition(record)){
            selected.append(record);
        }
    }

    FileHeader outHeader = primaryHeader;
    outHeader.signature = QStringLiteral("IBS2");
    const QByteArray plain = buildPlainPayload(outHeader, selected, error);
    if (plain.isEmpty() && !selected.isEmpty()){
        return false;
    }
    const bool encrypt = primaryEncrypted;
    return writeStorePayload(m_selectedPath, plain, (m_dataKey ? *m_dataKey : CaseStore::emptyKey()), encrypt, error);
}

bool SelectedStore::validateStructure(QString *error) const{
    FileHeader header;
    QVector<CaseRecord> records;
    bool encrypted = false;
    if (!loadStorePayload(m_selectedPath, (m_dataKey ? *m_dataKey : CaseStore::emptyKey()), &header, &records, &encrypted, error)){
        return false;
    }
    for (int index = 0; index < records.size(); ++index){
        if (!matchesSelectionCondition(records.at(index))){
            return fail(error, QStringLiteral("запись %1 не удовлетворяет условию отбора").arg(index));
        }
    }
    return true;
}

bool SelectedStore::countRecords(quint32 *count, QString *error) const{
    FileHeader header;
    QVector<CaseRecord> records;
    bool encrypted = false;
    if (!loadStorePayload(m_selectedPath, (m_dataKey ? *m_dataKey : CaseStore::emptyKey()), &header, &records, &encrypted, error)){
        return false;
    }
    if (count){
        *count = header.recordCount;
    }
    return true;
}
} // namespace game