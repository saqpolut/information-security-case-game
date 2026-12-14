#include "casestore.h"

#include "core/validation.h"
#include "security/dataprotection.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QSaveFile>
#include <QTemporaryFile>

#include <limits>

namespace game{

namespace{

bool fail(QString *error, const QString &message){
    if (error){
        *error = message;
    }
    return false;
}

bool openForRead(QFile *file, const QString &path, QString *error){
    if (!file->open(QIODevice::ReadOnly)){
        return fail(error, QStringLiteral("не удалось открыть файл базы для чтения"));
    }
    return true;
}

bool readHeaderBytes(QFile &file, FileHeader *header, QString *error){
    const QByteArray raw = file.read(BinaryLayout::headerSize);
    if (raw.size() != BinaryLayout::headerSize){
        return fail(error, QStringLiteral("заголовок файла обрезан"));
    }
    if (!decodeHeader(raw, header, error)){
        return false;
    }
    return true;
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

bool isEncryptedCaseFile(const QString &path, bool *encrypted, QString *error){
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)){
        return fail(error, QStringLiteral("не удалось открыть файл базы для чтения"));
    }
    if (!checkCaseFileSize(file, error)){
        return false;
    }
    const QByteArray prefix = file.read(DataProtection::kMagicSize);
    if (prefix.size() < 4){
        return fail(error, QStringLiteral("файл базы повреждён: неполный заголовок"));
    }
    if (prefix.startsWith("IBENC1")){
        if (encrypted) *encrypted = true;
        return true;
    }
    if (prefix.startsWith("IBCS") || prefix.startsWith("IBS2")){
        if (encrypted) *encrypted = false;
        return true;
    }
    if (encrypted) *encrypted = false;
    return fail(error, QStringLiteral("неизвестный формат файла базы"));
}

bool createPrivateTempFile(QTemporaryFile *tmp, const QString &dirPath, const QString &templateName, QString *error)
{
    QDir dir(dirPath);
    if (!dir.exists()){
        return fail(error, QStringLiteral("не удалось открыть временный файл для записи"));
    }
    tmp->setFileTemplate(dir.filePath(templateName));
    tmp->setAutoRemove(true);
    if (!tmp->open()){
        return fail(error, QStringLiteral("не удалось открыть временный файл для записи"));
    }
    QString permError;
    if (!ensurePrivateFilePermissions(tmp->fileName(), &permError)){
        tmp->close();
        return fail(error, permError.isEmpty()
                     ? QStringLiteral("не удалось установить права доступа к временному файлу данных")
                     : permError);
    }
    return true;
}

bool decryptStoreToTempPlain(const QString &sourcePath, const QByteArray &key, QTemporaryFile *plainTmp, QString *error){
    if (key.isEmpty()){
        return fail(error, QStringLiteral("файл базы зашифрован: выполните вход для доступа"));
    }
    QFile in(sourcePath);
    if (!in.open(QIODevice::ReadOnly)){
        return fail(error, QStringLiteral("не удалось открыть файл базы для чтения"));
    }
    if (!checkCaseFileSize(in, error)){
        return false;
    }
    const QString dirPath = QFileInfo(sourcePath).absoluteDir().absolutePath();
    if (!createPrivateTempFile(plainTmp, dirPath, QStringLiteral(".cases-plain-XXXXXX.tmp"), error)){
        return false;
    }
    if (!DataProtection::decryptToIoDevice(in, in.size(), key, aadForPath(sourcePath), *plainTmp, error)){
        plainTmp->close();
        return false;
    }
    if (!plainTmp->flush()){
        plainTmp->close();
        return fail(error, QStringLiteral("не удалось записать временный файл данных"));
    }
    if (!plainTmp->seek(0)){
        plainTmp->close();
        return fail(error, QStringLiteral("не удалось прочитать временный файл данных"));
    }
    return true;
}

qint64 maxPlainPayloadBytesForVersion(quint16 version){
    return static_cast<qint64>(BinaryLayout::headerSize)
           + static_cast<qint64>(CaseStore::kMaxSupportedRecordCount) * recordSizeForVersion(version);
}

qint64 maxEncryptedFileBytesForVersion(quint16 version){
    return maxPlainPayloadBytesForVersion(version) + 46;
}
bool readAndDecodePlainHeader(QIODevice &in, FileHeader *header, qint64 *expectedSize, QString *error){
    const QByteArray raw = in.read(BinaryLayout::headerSize);
    if (raw.size() != BinaryLayout::headerSize){
        return fail(error, QStringLiteral("заголовок файла обрезан"));
    }
    if (!decodeHeader(raw, header, error)){
        return false;
    }
    if (header->recordCount > CaseStore::kMaxSupportedRecordCount){
        return fail(error, QStringLiteral("файл базы превышает допустимый лимит записей (%1, максимум %2)")
            .arg(header->recordCount).arg(CaseStore::kMaxSupportedRecordCount));
    }
    const qint64 expected = plainPayloadSizeFor(header->version, header->recordCount);
    if (expected > maxPlainPayloadBytesForVersion(header->version)){
        return fail(error, fileTooLargeError(expected, maxPlainPayloadBytesForVersion(header->version)));
    }
    if (expectedSize){
        *expectedSize = expected;
    }
    return true;
}

bool encryptPlainTempToStoreFile(const QString &plainTempPath, const QString &targetPath, const QByteArray &key, QString *error){
    if (key.isEmpty()){
        return fail(error, QStringLiteral("для записи защищённого файла требуется ключ"));
    }
    return DataProtection::encryptFileToFile(plainTempPath, key, aadForPath(targetPath), targetPath, error);
}

struct PlainScanResult{
    FileHeader header;
    bool found = false;
    quint32 foundIndex = 0;
    CaseRecord foundRecord;
};

bool scanPlainRecords(const QString &path, const QString &normalizedKey, PlainScanResult *result, QString *error){
    QFile file(path);
    if (!openForRead(&file, path, error)){
        return false;
    }
    if (!checkCaseFileSize(file, error)){
        return false;
    }
    if (!readHeaderBytes(file, &result->header, error)){
        return false;
    }
    if (result->header.recordCount > CaseStore::kMaxSupportedRecordCount){
        return fail(error, QStringLiteral("файл базы превышает допустимый лимит записей (%1, максимум %2)")
                .arg(result->header.recordCount).arg(CaseStore::kMaxSupportedRecordCount));
    }
    const int recSize = recordSizeForVersion(result->header.version);
    const qint64 expectedSize = plainPayloadSizeFor(result->header.version, result->header.recordCount);
    if (file.size() != expectedSize){
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }
    for (quint32 index = 0; index < result->header.recordCount; ++index){
        const QByteArray raw = file.read(recSize);
        if (raw.size() != recSize){
            return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
        }
        CaseRecord current;
        QString localError;
        if (!decodeRecordForVersion(raw, result->header.version, &current, &localError)){
            return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
        }
        if (!keysEqual(current.key, normalizedKey)){
            continue;
        }
        if (result->found){
            return fail(error, QStringLiteral("в базе обнаружен дубликат ключа"));
        }
        result->found = true;
        result->foundIndex = index;
        result->foundRecord = current;
    }
    return true;
}

bool beginPlainRewrite(const QString &sourcePath, QSaveFile *out, FileHeader *header, QString *error){
    QFile source(sourcePath);
    if (!openForRead(&source, sourcePath, error)){
        return false;
    }
    if (!checkCaseFileSize(source, error)){
        return false;
    }
    if (!readHeaderBytes(source, header, error)){
        return false;
    }
    if (header->recordCount > CaseStore::kMaxSupportedRecordCount){
        return fail(error, QStringLiteral("файл базы превышает допустимый лимит записей (%1, максимум %2)")
                .arg(header->recordCount).arg(CaseStore::kMaxSupportedRecordCount));
    }
    const qint64 expectedSize = plainPayloadSizeFor(header->version, header->recordCount);
    if (source.size() != expectedSize){
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }
    QString dirError;
    if (!ensurePrivateParentDirectory(sourcePath, &dirError)){
        return fail(error, dirError);
    }
    out->setFileName(sourcePath);
    if (!out->open(QIODevice::WriteOnly)){
        return fail(error, QStringLiteral("не удалось открыть временный файл для записи"));
    }
    QString permError;
    if (!ensurePrivatePermissionsForSaveFile(*out, &permError)){
        out->cancelWriting();
        return fail(error, permError.isEmpty()
                     ? QStringLiteral("не удалось установить права доступа к временному файлу данных")
                     : permError);
    }
    const QByteArray headerBytes = encodeHeader(*header, error);
    if (headerBytes.isEmpty()){
        out->cancelWriting();
        return false;
    }
    if (out->write(headerBytes) != headerBytes.size()){
        out->cancelWriting();
        return fail(error, QStringLiteral("ошибка записи во временный файл"));
    }
    return true;
}

bool commitPlainRewrite(QSaveFile *out, const FileHeader &header, QString *error){
    const QByteArray headerBytes = encodeHeader(header, error);
    if (headerBytes.isEmpty()){
        out->cancelWriting();
        return false;
    }
    if (!out->seek(0)){
        out->cancelWriting();
        return fail(error, QStringLiteral("ошибка записи во временный файл"));
    }
    if (out->write(headerBytes) != headerBytes.size()){
        out->cancelWriting();
        return fail(error, QStringLiteral("ошибка записи во временный файл"));
    }
    if (!out->commit()){
        return fail(error, QStringLiteral("не удалось зафиксировать запись файла базы"));
    }
    QString permError;
    if (!ensurePrivateFilePermissions(out->fileName(), &permError)){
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


bool decodePlainPayload(const QByteArray &payload, FileHeader *header, QVector<QByteArray> *records, QString *error){
    if (payload.size() < BinaryLayout::headerSize){
        return fail(error, QStringLiteral("заголовок файла обрезан"));
    }
    FileHeader h;
    if (!decodeHeader(payload.left(BinaryLayout::headerSize), &h, error)){
        return false;
    }
    if (h.recordCount > CaseStore::kMaxSupportedRecordCount){
        return fail(error, QStringLiteral("файл базы превышает допустимый лимит записей (%1, максимум %2)")
                .arg(h.recordCount).arg(CaseStore::kMaxSupportedRecordCount));
    }
    const int recSize = recordSizeForVersion(h.version);
    const qint64 expectedSize = plainPayloadSizeFor(h.version, h.recordCount);
    if (expectedSize > maxPlainPayloadBytesForVersion(h.version)){
        return fail(error, fileTooLargeError(expectedSize, maxPlainPayloadBytesForVersion(h.version)));
    }
    if (payload.size() != expectedSize){
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }
    QVector<QByteArray> out;
    out.reserve(static_cast<int>(h.recordCount));
    for (quint32 i = 0; i < h.recordCount; ++i){
        const int offset = BinaryLayout::headerSize + static_cast<int>(i) * recSize;
        const QByteArray raw = payload.mid(offset, recSize);
        CaseRecord rec;
        QString localError;
        if (!decodeRecordForVersion(raw, h.version, &rec, &localError)){
            return fail(error, QStringLiteral("запись %1: %2").arg(i).arg(localError));
        }
        out.append(raw);
    }
    if (header) *header = h;
    if (records) *records = out;
    return true;
}

bool loadStorePayload(const QString &path, const QByteArray &key, FileHeader *header, QVector<QByteArray> *records, bool *encrypted, QString *error){
    QByteArray fileData;
    if (!readWholeFile(path, &fileData, error)){
        return false;
    }
    if (DataProtection::isEncryptedContainer(fileData)){
        if (key.isEmpty()){
            return fail(error, QStringLiteral("файл базы зашифрован: выполните вход для доступа"));
        }
        QByteArray plain;
        if (!DataProtection::decrypt(fileData, key, aadForPath(path), &plain, error)) {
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
            *error = QStringLiteral("Данные сохранены, но не удалось проверить/установить права доступа к файлу: %1")
                     .arg(permError);
        }
        return true;
    }
    if (error){
        error->clear();
    }
    return true;
}

QByteArray buildPlainPayload(const FileHeader &header, const QVector<QByteArray> &records, QString *error){
    const QByteArray headerBytes = encodeHeader(header, error);
    if (headerBytes.isEmpty()){
        return {};
    }
    const int recSize = recordSizeForVersion(header.version);
    QByteArray payload;
    payload.reserve(headerBytes.size() + records.size() * recSize);
    payload.append(headerBytes);
    for (const QByteArray &r : records){
        if (r.size() != recSize){
            fail(error, QStringLiteral("внутренняя ошибка формата записи"));
            return {};
        }
        payload.append(r);
    }
    return payload;
}

bool readRawRecord(QFile &file, quint32 index, int recSize, QByteArray *raw, QString *error){
    *raw = file.read(recSize);
    if (raw->size() != recSize){
        return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
    }
    return true;
}

bool validateRawRecord(const QByteArray &raw, quint32 index, quint16 version, CaseRecord *record, QString *error){
    CaseRecord decoded;
    QString localError;
    if (!decodeRecordForVersion(raw, version, &decoded, &localError)){
        return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
    }
    if (record){
        *record = decoded;
    }
    return true;
}

bool writeChunk(QSaveFile &out, const QByteArray &bytes, QString *error){
    if (out.write(bytes) != bytes.size()){
        return fail(error, QStringLiteral("ошибка записи во временный файл"));
    }
    return true;
}

bool scanForKey(const QString &path, const QString &normalizedKey, CaseRecord *record, QString *error){
    QFile file(path);
    if (!openForRead(&file, path, error)){
        return false;
    }
    if (!checkCaseFileSize(file, error)){
        return false;
    }

    FileHeader header;
    if (!readHeaderBytes(file, &header, error)){
        return false;
    }
    const int recSize = recordSizeForVersion(header.version);
    const qint64 expectedSize = plainPayloadSizeFor(header.version, header.recordCount);
    if (file.size() != expectedSize){
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }

    for (quint32 index = 0; index < header.recordCount; ++index){
        QByteArray raw;
        if (!readRawRecord(file, index, recSize, &raw, error)){
            return false;
        }
        CaseRecord current;
        if (!validateRawRecord(raw, index, header.version, &current, error)){
            return false;
        }
        if (keysEqual(current.key, normalizedKey)){
            if (record){
                *record = current;
            }
            return true;
        }
    }
    return false;
}

bool progressAffectsChange(const CaseRecord &oldRecord, const CaseRecord &newRecord){
    for (int stageIndex = 0; stageIndex < 3; ++stageIndex){
        const Stage &oldStage = oldRecord.stages[static_cast<quint8>(stageIndex)];
        const Stage &newStage = newRecord.stages[static_cast<quint8>(stageIndex)];
        if (oldStage.text != newStage.text){
            return true;
        }
        for (int optionIndex = 0; optionIndex < 3; ++optionIndex){
            const Option &oldOption = oldStage.options[static_cast<quint8>(optionIndex)];
            const Option &newOption = newStage.options[static_cast<quint8>(optionIndex)];
            if (oldOption.text != newOption.text
                || oldOption.points != newOption.points
                || oldOption.consequence != newOption.consequence
                || oldOption.explanation != newOption.explanation){
                return true;
            }
        }
    }
    return false;
}

} // namespace

QString CaseStore::defaultPath(){
    return QDir::current().filePath(QStringLiteral("cases.bin"));
}

const QByteArray &CaseStore::emptyKey(){
    static const QByteArray empty;
    return empty;
}

static const QByteArray &emptyKeyRef() { return CaseStore::emptyKey(); }

CaseStore::CaseStore(QString filePath, const QByteArray *dataKey)
    : m_filePath(std::move(filePath))
    , m_dataKey(dataKey){}

QString CaseStore::filePath() const{
    return m_filePath;
}

bool CaseStore::exists() const{
    return QFileInfo::exists(m_filePath);
}

bool CaseStore::hasDataKey() const{
    return m_dataKey && !m_dataKey->isEmpty();
}

bool CaseStore::initializeEmpty(QString *error) const{
    if (exists()){
        return fail(error, QStringLiteral("файл базы уже существует"));
    }

    FileHeader header;
    header.signature = QStringLiteral("IBCS");
    header.version = BinaryLayout::formatVersion;
    header.reserved = 0;
    header.recordCount = 0;

    const QByteArray plain = buildPlainPayload(header, {}, error);
    if (plain.isEmpty()){
        return false;
    }

    if (!writeStorePayload(m_filePath, plain, (m_dataKey ? *m_dataKey : emptyKeyRef()), (m_dataKey && !m_dataKey->isEmpty()), error)){
        return false;
    }
    return true;
}

bool CaseStore::validateStructure(QString *error) const{
    FileHeader header;
    QVector<QByteArray> records;
    bool encrypted = false;
    return loadStorePayload(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), &header, &records, &encrypted, error);
}

bool CaseStore::readHeader(FileHeader *header, QString *error) const{
    QVector<QByteArray> records;
    bool encrypted = false;
    return loadStorePayload(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), header, &records, &encrypted, error);
}

bool CaseStore::countRecords(quint32 *count, QString *error) const{
    FileHeader header;
    if (!readHeader(&header, error)){
        return false;
    }
    *count = header.recordCount;
    return true;
}

bool CaseStore::listPage(int pageNumber, int pageSize, QVector<CaseRecord> *records, QString *error) const{
    if (pageNumber < 0 || pageSize <= 0){
        return fail(error, QStringLiteral("некорректные параметры страницы"));
    }
    const qint64 first = static_cast<qint64>(pageNumber) * pageSize;
    const qint64 last = first + pageSize;
    QVector<CaseRecord> page;
    const bool ok = forEachRecord([&](const CaseRecord &record, quint32 index){
        if (static_cast<qint64>(index) >= first && static_cast<qint64>(index) < last){
            page.append(record);
        }
        return true;
    }, error);
    if (!ok){
        return false;
    }
    if (records) *records = page;
    return true;
}

bool CaseStore::forEachRecord(const std::function<bool(const CaseRecord &record, quint32 index)> &callback, QString *error) const{
    bool encrypted = false;
    if (!isEncryptedCaseFile(m_filePath, &encrypted, error)){
        return false;
    }

    if (encrypted){
        QTemporaryFile plainTmp;
        if (!decryptStoreToTempPlain(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), &plainTmp, error)){
            return false;
        }
        FileHeader header;
        qint64 expectedSize = 0;
        if (!readAndDecodePlainHeader(plainTmp, &header, &expectedSize, error)){
            return false;
        }
        if (plainTmp.size() != expectedSize){
            return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
        }
        const int recSize = recordSizeForVersion(header.version);
        for (quint32 index = 0; index < header.recordCount; ++index){
            const QByteArray raw = plainTmp.read(recSize);
            if (raw.size() != recSize){
                return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
            }
            CaseRecord record;
            QString localError;
            if (!decodeRecordForVersion(raw, header.version, &record, &localError)){
                return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
            }
            if (!callback(record, index)){
                return true;
            }
        }
        return true;
    }

    QFile file(m_filePath);
    if (!openForRead(&file, m_filePath, error)){
        return false;
    }
    FileHeader header;
    if (!readHeaderBytes(file, &header, error)){
        return false;
    }
    const int recSize = recordSizeForVersion(header.version);
    const qint64 expectedSize = plainPayloadSizeFor(header.version, header.recordCount);
    if (file.size() != expectedSize){
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }
    for (quint32 index = 0; index < header.recordCount; ++index){
        const QByteArray raw = file.read(recSize);
        if (raw.size() != recSize){
            return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
        }
        CaseRecord record;
        QString localError;
        if (!decodeRecordForVersion(raw, header.version, &record, &localError)){
            return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
        }
        if (!callback(record, index)){
            return true;
        }
    }
    return true;
}

bool CaseStore::findByKey(const QString &key, CaseRecord *record, QString *error) const{
    const QString normalized = normalizeKey(key);
    if (!isValidKeyFormat(normalized)){
        return fail(error, QStringLiteral("ключ должен иметь формат CASE-NNN"));
    }
    bool found = false;
    CaseRecord foundRecord;
    const bool ok = forEachRecord([&](const CaseRecord &current, quint32){
        if (!keysEqual(current.key, normalized)){
            return true;
        }
        found = true;
        foundRecord = current;
        return false;
    }, error);
    if (!ok){
        return false;
    }
    if (!found){
        return fail(error, QStringLiteral("запись с таким ключом не найдена"));
    }
    if (record){
        *record = foundRecord;
    }
    return true;
}

static bool ensureStoreIsCurrentFormat(const QString &path, const QByteArray &key, QString *error){
    FileHeader header;
    QVector<QByteArray> records;
    bool encrypted = false;

    QByteArray fileData;
    if (!readWholeFile(path, &fileData, error)){
        return false;
    }
    QByteArray plain;
    if (DataProtection::isEncryptedContainer(fileData)){
        if (key.isEmpty()){
            return fail(error, QStringLiteral("файл базы зашифрован: выполните вход для доступа"));
        }
        if (!DataProtection::decrypt(fileData, key, aadForPath(path), &plain, error)){
            return false;
        }
        encrypted = true;
    }else{
        plain = fileData;
        encrypted = false;
    }
    if (plain.size() < BinaryLayout::headerSize){
        return fail(error, QStringLiteral("заголовок файла обрезан"));
    }
    if (!decodeHeader(plain.left(BinaryLayout::headerSize), &header, error)){
        return false;
    }
    if (header.version == BinaryLayout::formatVersion){
        if (error) error->clear();
        return true;
    }

    if (!decodePlainPayload(plain, &header, &records, error)){
        return false;
    }
    FileHeader outHeader = header;
    outHeader.version = BinaryLayout::formatVersion;
    QVector<QByteArray> outRecords;
    outRecords.reserve(records.size());
    for (int i = 0; i < records.size(); ++i){
        CaseRecord rec;
        QString localError;
        if (!decodeRecordForVersion(records.at(i), header.version, &rec, &localError)){
            return fail(error, QStringLiteral("запись %1: %2").arg(i).arg(localError));
        }
        const QByteArray encoded = encodeRecord(rec, &localError);
        if (encoded.isEmpty()){
            return fail(error, localError.isEmpty() ? QStringLiteral("ошибка кодирования записи") : localError);
        }
        outRecords.append(encoded);
    }
    const QByteArray outPlain = buildPlainPayload(outHeader, outRecords, error);
    if (outPlain.isEmpty() && !outRecords.isEmpty()){
        return false;
    }
    return writeStorePayload(path, outPlain, key, encrypted, error);
}

bool CaseStore::add(const CaseRecord &record, QString *error) const{
    if (!ensureStoreIsCurrentFormat(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), error)){
        return false;
    }
    const QString normalized = normalizeKey(record.key);
    if (!isValidKeyFormat(normalized)){
        return fail(error, QStringLiteral("ключ должен иметь формат CASE-NNN"));
    }

    CaseRecord prepared = record;
    prepared.key = normalized;
    const QByteArray recordBytes = encodeRecord(prepared, error);
    if (recordBytes.isEmpty()){
        return false;
    }

    bool encrypted = false;
    if (!isEncryptedCaseFile(m_filePath, &encrypted, error)){
        return false;
    }

    if (encrypted){
        QTemporaryFile plainTmp;
        if (!decryptStoreToTempPlain(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), &plainTmp, error)){
            return false;
        }
        FileHeader header;
        qint64 expectedSize = 0;
        if (!readAndDecodePlainHeader(plainTmp, &header, &expectedSize, error)){
            return false;
        }
        if (plainTmp.size() != expectedSize){
            return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
        }
        if (header.recordCount == std::numeric_limits<quint32>::max()){
            return fail(error, QStringLiteral("превышено максимальное число записей"));
        }

        QTemporaryFile outTmp;
        if (!createPrivateTempFile(&outTmp, QFileInfo(m_filePath).absoluteDir().absolutePath(), QStringLiteral(".cases-out-XXXXXX.tmp"), error)){
            return false;
        }
        FileHeader outHeader = header;
        const QByteArray placeholder = encodeHeader(outHeader, error);
        if (placeholder.isEmpty() || outTmp.write(placeholder) != placeholder.size()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }

        const int recSize = recordSizeForVersion(header.version);
        for (quint32 index = 0; index < header.recordCount; ++index){
            const QByteArray raw = plainTmp.read(recSize);
            if (raw.size() != recSize){
                return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
            }
            CaseRecord current;
            QString localError;
            if (!decodeRecordForVersion(raw, header.version, &current, &localError)){
                return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
            }
            if (keysEqual(current.key, normalized)){
                return fail(error, QStringLiteral("дубликат ключа записи"));
            }
            if (outTmp.write(raw) != raw.size()){
                return fail(error, QStringLiteral("ошибка записи во временный файл"));
            }
        }
        if (outTmp.write(recordBytes) != recordBytes.size()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
        outHeader.recordCount = header.recordCount + 1;
        const QByteArray finalHeader = encodeHeader(outHeader, error);
        if (finalHeader.isEmpty() || !outTmp.seek(0) || outTmp.write(finalHeader) != finalHeader.size()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
        if (!outTmp.flush()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
        return encryptPlainTempToStoreFile(outTmp.fileName(), m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), error);
    }

    PlainScanResult scan;
    if (!scanPlainRecords(m_filePath, normalized, &scan, error)){
        return false;
    }
    if (scan.found){
        return fail(error, QStringLiteral("дубликат ключа записи"));
    }
    if (scan.header.recordCount == std::numeric_limits<quint32>::max()){
        return fail(error, QStringLiteral("превышено максимальное число записей"));
    }

    QFile source(m_filePath);
    if (!openForRead(&source, m_filePath, error)){
        return false;
    }
    FileHeader sourceHeader;
    if (!readHeaderBytes(source, &sourceHeader, error)){
        return false;
    }
    QSaveFile out;
    FileHeader outHeader = sourceHeader;
    QString dirError;
    if (!ensurePrivateParentDirectory(m_filePath, &dirError)){
        return fail(error, dirError);
    }
    out.setFileName(m_filePath);
    if (!out.open(QIODevice::WriteOnly)){
        return fail(error, QStringLiteral("не удалось открыть временный файл для записи"));
    }
    QString permError;
    if (!ensurePrivatePermissionsForSaveFile(out, &permError)){
        out.cancelWriting();
        return fail(error, permError.isEmpty()
                     ? QStringLiteral("не удалось установить права доступа к временному файлу данных") : permError);
    }
    const QByteArray placeholder = encodeHeader(outHeader, error);
    if (placeholder.isEmpty() || out.write(placeholder) != placeholder.size()){
        out.cancelWriting();
        return fail(error, QStringLiteral("ошибка записи во временный файл"));
    }

    const int recSize = recordSizeForVersion(sourceHeader.version);
    for (quint32 index = 0; index < sourceHeader.recordCount; ++index){
        const QByteArray raw = source.read(recSize);
        if (raw.size() != recSize){
            out.cancelWriting();
            return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
        }
        CaseRecord current;
        QString localError;
        if (!decodeRecordForVersion(raw, sourceHeader.version, &current, &localError)){
            out.cancelWriting();
            return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
        }
        if (keysEqual(current.key, normalized)){
            out.cancelWriting();
            return fail(error, QStringLiteral("дубликат ключа записи"));
        }
        if (out.write(raw) != raw.size()){
            out.cancelWriting();
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
    }
    if (out.write(recordBytes) != recordBytes.size()){
        out.cancelWriting();
        return fail(error, QStringLiteral("ошибка записи во временный файл"));
    }
    outHeader.recordCount = sourceHeader.recordCount + 1;
    return commitPlainRewrite(&out, outHeader, error);
}

bool CaseStore::update(const CaseRecord &record, QString *error) const{
    if (!ensureStoreIsCurrentFormat(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), error)){
        return false;
    }
    const QString normalized = normalizeKey(record.key);
    if (!isValidKeyFormat(normalized)){
        return fail(error, QStringLiteral("ключ должен иметь формат CASE-NNN"));
    }

    bool encrypted = false;
    if (!isEncryptedCaseFile(m_filePath, &encrypted, error)){
        return false;
    }

    if (encrypted){
        QTemporaryFile plainTmp;
        if (!decryptStoreToTempPlain(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), &plainTmp, error)){
            return false;
        }
        FileHeader header;
        qint64 expectedSize = 0;
        if (!readAndDecodePlainHeader(plainTmp, &header, &expectedSize, error)){
            return false;
        }
        if (plainTmp.size() != expectedSize){
            return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
        }
        QTemporaryFile outTmp;
        if (!createPrivateTempFile(&outTmp, QFileInfo(m_filePath).absoluteDir().absolutePath(),
                                   QStringLiteral(".cases-out-XXXXXX.tmp"), error)){
            return false;
        }
        const QByteArray placeholder = encodeHeader(header, error);
        if (placeholder.isEmpty() || outTmp.write(placeholder) != placeholder.size()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }

        bool updated = false;
        const int recSize = recordSizeForVersion(header.version);
        for (quint32 index = 0; index < header.recordCount; ++index){
            const QByteArray raw = plainTmp.read(recSize);
            if (raw.size() != recSize){
                return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
            }
            CaseRecord current;
            QString localError;
            if (!decodeRecordForVersion(raw, header.version, &current, &localError)){
                return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
            }
            QByteArray toWrite = raw;
            if (keysEqual(current.key, normalized)){
                if (updated){
                    return fail(error, QStringLiteral("в базе обнаружен дубликат ключа"));
                }
                CaseRecord effective = record;
                effective.key = normalized;
                if (progressAffectsChange(current, effective)){
                    effective.progress = Progress();
                }else{
                    effective.progress = current.progress;
                }
                toWrite = encodeRecord(effective, error);
                if (toWrite.isEmpty()){
                    return false;
                }
                updated = true;
            }
            if (outTmp.write(toWrite) != toWrite.size()){
                return fail(error, QStringLiteral("ошибка записи во временный файл"));
            }
        }
        if (!updated){
            return fail(error, QStringLiteral("запись с таким ключом не найдена"));
        }
        if (!outTmp.flush()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
        return encryptPlainTempToStoreFile(outTmp.fileName(), m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), error);
    }

    QFile source(m_filePath);
    if (!openForRead(&source, m_filePath, error)){
        return false;
    }
    if (!checkCaseFileSize(source, error)){
        return false;
    }
    FileHeader sourceHeader;
    if (!readHeaderBytes(source, &sourceHeader, error)){
        return false;
    }
    const int recSize = recordSizeForVersion(sourceHeader.version);
    const qint64 expectedSize = plainPayloadSizeFor(sourceHeader.version, sourceHeader.recordCount);
    if (source.size() != expectedSize){
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }

    QString dirError;
    if (!ensurePrivateParentDirectory(m_filePath, &dirError)){
        return fail(error, dirError);
    }
    QSaveFile out(m_filePath);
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
    const QByteArray placeholder = encodeHeader(sourceHeader, error);
    if (placeholder.isEmpty() || out.write(placeholder) != placeholder.size()){
        out.cancelWriting();
        return fail(error, QStringLiteral("ошибка записи во временный файл"));
    }

    bool updated = false;
    for (quint32 index = 0; index < sourceHeader.recordCount; ++index){
        const QByteArray raw = source.read(recSize);
        if (raw.size() != recSize){
            out.cancelWriting();
            return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
        }
        CaseRecord current;
        QString localError;
        if (!decodeRecordForVersion(raw, sourceHeader.version, &current, &localError)){
            out.cancelWriting();
            return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
        }
        QByteArray toWrite = raw;
        if (keysEqual(current.key, normalized)){
            if (updated){
                out.cancelWriting();
                return fail(error, QStringLiteral("в базе обнаружен дубликат ключа"));
            }
            CaseRecord effective = record;
            effective.key = normalized;
            if (progressAffectsChange(current, effective)){
                effective.progress = Progress();
            }else{
                effective.progress = current.progress;
            }
            toWrite = encodeRecord(effective, error);
            if (toWrite.isEmpty()){
                out.cancelWriting();
                return false;
            }
            updated = true;
        }
        if (out.write(toWrite) != toWrite.size()){
            out.cancelWriting();
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
    }
    if (!updated){
        out.cancelWriting();
        return fail(error, QStringLiteral("запись с таким ключом не найдена"));
    }
    return commitPlainRewrite(&out, sourceHeader, error);
}

bool CaseStore::updateProgress(const QString &key, const Progress &progress, QString *error) const{
    if (!ensureStoreIsCurrentFormat(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), error)){
        return false;
    }
    const QString normalized = normalizeKey(key);
    if (!isValidKeyFormat(normalized)){
        return fail(error, QStringLiteral("ключ должен иметь формат CASE-NNN"));
    }
    const ValidationResult validation = validateProgress(progress);
    if (!validation.ok()){
        return fail(error, validation.firstMessage());
    }

    bool encrypted = false;
    if (!isEncryptedCaseFile(m_filePath, &encrypted, error)){
        return false;
    }

    if (encrypted){
        QTemporaryFile plainTmp;
        if (!decryptStoreToTempPlain(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), &plainTmp, error)) {
            return false;
        }
        FileHeader header;
        qint64 expectedSize = 0;
        if (!readAndDecodePlainHeader(plainTmp, &header, &expectedSize, error)){
            return false;
        }
        if (plainTmp.size() != expectedSize){
            return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
        }
        QTemporaryFile outTmp;
        if (!createPrivateTempFile(&outTmp, QFileInfo(m_filePath).absoluteDir().absolutePath(),
                                   QStringLiteral(".cases-out-XXXXXX.tmp"), error)){
            return false;
        }
        const QByteArray placeholder = encodeHeader(header, error);
        if (placeholder.isEmpty() || outTmp.write(placeholder) != placeholder.size()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }

        bool updated = false;
        const int recSize = recordSizeForVersion(header.version);
        for (quint32 index = 0; index < header.recordCount; ++index){
            const QByteArray raw = plainTmp.read(recSize);
            if (raw.size() != recSize){
                return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
            }
            CaseRecord current;
            QString localError;
            if (!decodeRecordForVersion(raw, header.version, &current, &localError)){
                return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
            }
            QByteArray toWrite = raw;
            if (keysEqual(current.key, normalized)){
                if (updated){
                    return fail(error, QStringLiteral("в базе обнаружен дубликат ключа"));
                }
                current.progress = progress;
                const QByteArray encoded = encodeRecord(current, error);
                if (encoded.isEmpty()){
                    return false;
                }
                toWrite = raw;
                toWrite.replace(BinaryLayout::progressOffset, BinaryLayout::progressSize,
                                encoded.mid(BinaryLayout::progressOffset, BinaryLayout::progressSize));
                updated = true;
            }
            if (outTmp.write(toWrite) != toWrite.size()){
                return fail(error, QStringLiteral("ошибка записи во временный файл"));
            }
        }
        if (!updated){
            return fail(error, QStringLiteral("запись с таким ключом не найдена"));
        }
        if (!outTmp.flush()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
        return encryptPlainTempToStoreFile(outTmp.fileName(), m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), error);
    }

    QFile source(m_filePath);
    if (!openForRead(&source, m_filePath, error)){
        return false;
    }
    if (!checkCaseFileSize(source, error)){
        return false;
    }
    FileHeader sourceHeader;
    if (!readHeaderBytes(source, &sourceHeader, error)){
        return false;
    }
    const int recSize = recordSizeForVersion(sourceHeader.version);
    const qint64 expectedSize = plainPayloadSizeFor(sourceHeader.version, sourceHeader.recordCount);
    if (source.size() != expectedSize){
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }

    QString dirError;
    if (!ensurePrivateParentDirectory(m_filePath, &dirError)){
        return fail(error, dirError);
    }
    QSaveFile out(m_filePath);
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
    const QByteArray placeholder = encodeHeader(sourceHeader, error);
    if (placeholder.isEmpty() || out.write(placeholder) != placeholder.size()){
        out.cancelWriting();
        return fail(error, QStringLiteral("ошибка записи во временный файл"));
    }

    bool updated = false;
    for (quint32 index = 0; index < sourceHeader.recordCount; ++index){
        const QByteArray raw = source.read(BinaryLayout::recordSize);
        if (raw.size() != BinaryLayout::recordSize){
            out.cancelWriting();
            return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
        }
        CaseRecord current;
        QString localError;
        if (!decodeRecord(raw, &current, &localError)){
            out.cancelWriting();
            return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
        }
        QByteArray toWrite = raw;
        if (keysEqual(current.key, normalized)){
            if (updated){
                out.cancelWriting();
                return fail(error, QStringLiteral("в базе обнаружен дубликат ключа"));
            }
            current.progress = progress;
            const QByteArray encoded = encodeRecord(current, error);
            if (encoded.isEmpty()){
                out.cancelWriting();
                return false;
            }
            toWrite = raw;
            toWrite.replace(BinaryLayout::progressOffset, BinaryLayout::progressSize,
                            encoded.mid(BinaryLayout::progressOffset, BinaryLayout::progressSize));
            updated = true;
        }
        if (out.write(toWrite) != toWrite.size()){
            out.cancelWriting();
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
    }
    if (!updated){
        out.cancelWriting();
        return fail(error, QStringLiteral("запись с таким ключом не найдена"));
    }
    return commitPlainRewrite(&out, sourceHeader, error);
}

bool CaseStore::remove(const QString &key, QString *error) const{
    if (!ensureStoreIsCurrentFormat(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), error)){
        return false;
    }
    const QString normalized = normalizeKey(key);
    if (!isValidKeyFormat(normalized)){
        return fail(error, QStringLiteral("ключ должен иметь формат CASE-NNN"));
    }

    bool encrypted = false;
    if (!isEncryptedCaseFile(m_filePath, &encrypted, error)){
        return false;
    }

    if (encrypted){
        QTemporaryFile plainTmp;
        if (!decryptStoreToTempPlain(m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), &plainTmp, error)){
            return false;
        }
        FileHeader header;
        qint64 expectedSize = 0;
        if (!readAndDecodePlainHeader(plainTmp, &header, &expectedSize, error)){
            return false;
        }
        if (plainTmp.size() != expectedSize){
            return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
        }
        QTemporaryFile outTmp;
        if (!createPrivateTempFile(&outTmp, QFileInfo(m_filePath).absoluteDir().absolutePath(),
                                   QStringLiteral(".cases-out-XXXXXX.tmp"), error)){
            return false;
        }
        FileHeader outHeader = header;
        const QByteArray placeholder = encodeHeader(outHeader, error);
        if (placeholder.isEmpty() || outTmp.write(placeholder) != placeholder.size()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }

        bool removed = false;
        quint32 keptCount = 0;
        const int recSize = recordSizeForVersion(header.version);
        for (quint32 index = 0; index < header.recordCount; ++index){
            const QByteArray raw = plainTmp.read(recSize);
            if (raw.size() != recSize){
                return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
            }
            CaseRecord current;
            QString localError;
            if (!decodeRecordForVersion(raw, header.version, &current, &localError)){
                return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
            }
            if (keysEqual(current.key, normalized)){
                if (removed){
                    return fail(error, QStringLiteral("в базе обнаружен дубликат ключа"));
                }
                removed = true;
                continue;
            }
            if (outTmp.write(raw) != raw.size()){
                return fail(error, QStringLiteral("ошибка записи во временный файл"));
            }
            ++keptCount;
        }
        if (!removed){
            return fail(error, QStringLiteral("запись с таким ключом не найдена"));
        }
        outHeader.recordCount = keptCount;
        const QByteArray finalHeader = encodeHeader(outHeader, error);
        if (finalHeader.isEmpty() || !outTmp.seek(0) || outTmp.write(finalHeader) != finalHeader.size()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
        if (!outTmp.flush()){
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
        return encryptPlainTempToStoreFile(outTmp.fileName(), m_filePath, (m_dataKey ? *m_dataKey : emptyKeyRef()), error);
    }

    QFile source(m_filePath);
    if (!openForRead(&source, m_filePath, error)){
        return false;
    }
    if (!checkCaseFileSize(source, error)){
        return false;
    }
    FileHeader sourceHeader;
    if (!readHeaderBytes(source, &sourceHeader, error)){
        return false;
    }
    const int recSize = recordSizeForVersion(sourceHeader.version);
    const qint64 expectedSize = plainPayloadSizeFor(sourceHeader.version, sourceHeader.recordCount);
    if (source.size() != expectedSize){
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }

    QString dirError;
    if (!ensurePrivateParentDirectory(m_filePath, &dirError)){
        return fail(error, dirError);
    }
    QSaveFile out(m_filePath);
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
    const QByteArray placeholder = encodeHeader(sourceHeader, error);
    if (placeholder.isEmpty() || out.write(placeholder) != placeholder.size()){
        out.cancelWriting();
        return fail(error, QStringLiteral("ошибка записи во временный файл"));
    }

    bool removed = false;
    quint32 keptCount = 0;
    for (quint32 index = 0; index < sourceHeader.recordCount; ++index){
        const QByteArray raw = source.read(recSize);
        if (raw.size() != recSize){
            out.cancelWriting();
            return fail(error, QStringLiteral("запись %1 обрезана").arg(index));
        }
        CaseRecord current;
        QString localError;
        if (!decodeRecordForVersion(raw, sourceHeader.version, &current, &localError)){
            out.cancelWriting();
            return fail(error, QStringLiteral("запись %1: %2").arg(index).arg(localError));
        }
        if (keysEqual(current.key, normalized)){
            if (removed){
                out.cancelWriting();
                return fail(error, QStringLiteral("в базе обнаружен дубликат ключа"));
            }
            removed = true;
            continue;
        }
        if (out.write(raw) != raw.size()){
            out.cancelWriting();
            return fail(error, QStringLiteral("ошибка записи во временный файл"));
        }
        ++keptCount;
    }
    if (!removed){
        out.cancelWriting();
        return fail(error, QStringLiteral("запись с таким ключом не найдена"));
    }
    FileHeader outHeader = sourceHeader;
    outHeader.recordCount = keptCount;
    return commitPlainRewrite(&out, outHeader, error);
}

bool CaseStore::isEncrypted(QString *error) const{
    QByteArray data;
    if (!readWholeFile(m_filePath, &data, error)){
        return false;
    }
    if (DataProtection::isEncryptedContainer(data)){
        return true;
    }
    if (data.startsWith("IBCS") || data.startsWith("IBS2")){
        return false;
    }
    fail(error, QStringLiteral("неизвестный формат файла базы"));
    return false;
}

bool CaseStore::migrateLegacyPlaintextToEncrypted(QString *error) const{
    if (!m_dataKey || m_dataKey->isEmpty()){
        return fail(error, QStringLiteral("для миграции требуется ключ защиты данных"));
    }
    QByteArray data;
    if (!readWholeFile(m_filePath, &data, error)){
        return false;
    }
    if (DataProtection::isEncryptedContainer(data)){
        return fail(error, QStringLiteral("файл уже зашифрован"));
    }
    if (!(data.startsWith("IBCS") || data.startsWith("IBS2"))){
        return fail(error, QStringLiteral("неизвестный формат файла базы"));
    }
    FileHeader header;
    QVector<CaseRecord> records;
    QByteArray fileData = data;
    if (fileData.size() < BinaryLayout::headerSize){
        return fail(error, QStringLiteral("заголовок файла обрезан"));
    }
    FileHeader h;
    if (!decodeHeader(fileData.left(BinaryLayout::headerSize), &h, error)){
        return false;
    }
    const int recSize = recordSizeForVersion(h.version);
    const qint64 expectedSize = plainPayloadSizeFor(h.version, h.recordCount);
    const qint64 maxPlain = static_cast<qint64>(BinaryLayout::headerSize)
                            + static_cast<qint64>(kMaxSupportedRecordCount) * recSize;
    if (h.recordCount > kMaxSupportedRecordCount || expectedSize > maxPlain || fileData.size() != expectedSize){
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }
    records.clear();
    records.reserve(static_cast<int>(h.recordCount));
    for (quint32 i = 0; i < h.recordCount; ++i) {
        const int offset = BinaryLayout::headerSize + static_cast<int>(i) * recSize;
        const QByteArray raw = fileData.mid(offset, recSize);
        CaseRecord rec;
        QString localError;
        if (!decodeRecordForVersion(raw, h.version, &rec, &localError)) {
            return fail(error, QStringLiteral("запись %1: %2").arg(i).arg(localError));
        }
        records.append(rec);
    }
    header = h;
    header.version = BinaryLayout::formatVersion;
    const QByteArray headerBytes = encodeHeader(header, error);
    if (headerBytes.isEmpty()) return false;
    QByteArray plain;
    plain.reserve(headerBytes.size() + records.size() * BinaryLayout::recordSize);
    plain.append(headerBytes);
    for (const CaseRecord &rec : records) {
        const QByteArray encoded = encodeRecord(rec, error);
        if (encoded.isEmpty()) return false;
        plain.append(encoded);
    }
    return writeStorePayload(m_filePath, plain, (m_dataKey ? *m_dataKey : emptyKeyRef()), true, error);
}

bool CaseStore::migrateToCurrentFormat(QString *error) const{
    QByteArray data;
    if (!readWholeFile(m_filePath, &data, error)) {
        return false;
    }
    const bool encrypted = DataProtection::isEncryptedContainer(data);
    if (encrypted && (!m_dataKey || m_dataKey->isEmpty())) {
        return fail(error, QStringLiteral("файл базы зашифрован: выполните вход для доступа"));
    }

    QByteArray plain;
    if (encrypted) {
        if (!DataProtection::decrypt(data, (m_dataKey ? *m_dataKey : emptyKeyRef()), aadForPath(m_filePath), &plain, error)) {
            return false; // keep original
        }
    } else {
        if (!(data.startsWith("IBCS") || data.startsWith("IBS2"))) {
            return fail(error, QStringLiteral("неизвестный формат файла базы"));
        }
        plain = data;
    }

    if (plain.size() < BinaryLayout::headerSize) {
        return fail(error, QStringLiteral("заголовок файла обрезан"));
    }
    FileHeader header;
    if (!decodeHeader(plain.left(BinaryLayout::headerSize), &header, error)) {
        return false;
    }
    if (header.version == BinaryLayout::formatVersion && !encrypted) {
        if (error) error->clear();
        return true;
    }
    if (header.version == BinaryLayout::formatVersion && encrypted) {
        if (error) error->clear();
        return true;
    }

    const int recSize = recordSizeForVersion(header.version);
    const qint64 expectedSize = plainPayloadSizeFor(header.version, header.recordCount);
    const qint64 maxPlain = static_cast<qint64>(BinaryLayout::headerSize)
                            + static_cast<qint64>(kMaxSupportedRecordCount) * recSize;
    if (header.recordCount > kMaxSupportedRecordCount || expectedSize > maxPlain || plain.size() != expectedSize) {
        return fail(error, QStringLiteral("размер файла не соответствует числу записей"));
    }
    QVector<CaseRecord> records;
    records.reserve(static_cast<int>(header.recordCount));
    for (quint32 i = 0; i < header.recordCount; ++i) {
        const int offset = BinaryLayout::headerSize + static_cast<int>(i) * recSize;
        const QByteArray raw = plain.mid(offset, recSize);
        CaseRecord rec;
        QString localError;
        if (!decodeRecordForVersion(raw, header.version, &rec, &localError)) {
            return fail(error, QStringLiteral("запись %1: %2").arg(i).arg(localError));
        }
        records.append(rec);
    }

    FileHeader outHeader = header;
    outHeader.version = BinaryLayout::formatVersion;
    const QByteArray headerBytes = encodeHeader(outHeader, error);
    if (headerBytes.isEmpty()) return false;
    QByteArray outPlain;
    outPlain.reserve(headerBytes.size() + records.size() * BinaryLayout::recordSize);
    outPlain.append(headerBytes);
    for (const CaseRecord &rec : records) {
        const QByteArray encoded = encodeRecord(rec, error);
        if (encoded.isEmpty()) return false;
        outPlain.append(encoded);
    }

    return writeStorePayload(m_filePath, outPlain, (m_dataKey ? *m_dataKey : emptyKeyRef()), encrypted, error);
}
} // namespace game