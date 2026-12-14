#include "binarycodec.h"

#include "core/validation.h"

#include <QDataStream>
#include <QIODevice>
#include <QStringConverter>

namespace game{

static_assert(FieldLimits::situationBytes == BinaryLayout::situationSize, "situation limit does not match the binary layout");
static_assert(FieldLimits::stageTextBytes == BinaryLayout::stageTextSize, "stage limit does not match the binary layout");
static_assert(FieldLimits::optionTextBytes == BinaryLayout::optionTextSize, "option limit does not match the binary layout");
static_assert(FieldLimits::consequenceBytes == BinaryLayout::consequenceSize, "consequence limit does not match the binary layout");
static_assert(FieldLimits::explanationBytes == BinaryLayout::explanationSize, "explanation limit does not match the binary layout");

namespace{

bool fail(QString *error, const QString &message){
    if (error){
        *error = message;
    }
    return false;
}

bool isKnownSignature(const QString &signature){
    return signature == QLatin1String("IBCS") || signature == QLatin1String("IBS2");
}

bool writeFixedString(QDataStream &out, const QString &value, int fieldSize, const QString &field, QString *error){
    const ValidationResult validation = validateText(value, fieldSize - 1, field);
    if (!validation.ok()){
        return fail(error, validation.firstMessage());
    }

    const QByteArray bytes = value.toUtf8();
    out.writeRawData(bytes.constData(), bytes.size());

    const char terminator = '\0';
    out.writeRawData(&terminator, 1);

    const int paddingSize = fieldSize - bytes.size() - 1;
    if (paddingSize > 0){
        const QByteArray padding(paddingSize, '\0');
        out.writeRawData(padding.constData(), paddingSize);
    }
    return out.status() == QDataStream::Ok;
}

bool readFixedString(QDataStream &in, int fieldSize, const QString &field, QString *value, QString *error){
    QByteArray raw(fieldSize, Qt::Uninitialized);
    in.readRawData(raw.data(), fieldSize);
    if (in.status() != QDataStream::Ok){
        return fail(error, QStringLiteral("не удалось прочитать строковое поле"));
    }

    const int terminator = raw.indexOf('\0');
    if (terminator < 0){
        return fail(error, QStringLiteral("строковое поле не завершено нулём"));
    }
    for (int index = terminator; index < fieldSize; ++index){
        if (raw.at(index) != '\0'){
            return fail(error, QStringLiteral("нарушено заполнение строкового поля"));
        }
    }

    const QByteArray bytes = raw.left(terminator);
    QStringDecoder decoder(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
    const QString decoded = decoder.decode(bytes);
    if (decoder.hasError()){
        return fail(error, QStringLiteral("строковое поле содержит некорректную UTF-8"));
    }

    const ValidationResult validation = validateText(decoded, fieldSize - 1, field);
    if (!validation.ok()){
        return fail(error, validation.firstMessage());
    }

    *value = decoded;
    return true;
}

struct RecordLayout{
    int recordSize = 0;
    int keySize = 0;
    int titleSize = 0;
    int themeSize = 0;
    int situationSize = 0;
    int stageTextSize = 0;
    int optionTextSize = 0;
    int consequenceSize = 0;
    int explanationSize = 0;
};

RecordLayout layoutForVersion(quint16 version){
    if (version == BinaryLayoutV2::formatVersion){
        return {BinaryLayoutV2::recordSize,
                BinaryLayoutV2::keySize,
                BinaryLayoutV2::titleSize,
                BinaryLayoutV2::themeSize,
                BinaryLayoutV2::situationSize,
                BinaryLayoutV2::stageTextSize,
                BinaryLayoutV2::optionTextSize,
                BinaryLayoutV2::consequenceSize,
                BinaryLayoutV2::explanationSize};
    }
    return {BinaryLayout::recordSize,
            BinaryLayout::keySize,
            BinaryLayout::titleSize,
            BinaryLayout::themeSize,
            BinaryLayout::situationSize,
            BinaryLayout::stageTextSize,
            BinaryLayout::optionTextSize,
            BinaryLayout::consequenceSize,
            BinaryLayout::explanationSize};
}

} // namespace

QByteArray encodeHeader(const FileHeader &header, QString *error){
    if (!isKnownSignature(header.signature)){
        fail(error, QStringLiteral("неподдерживаемая сигнатура"));
        return {};
    }
    if (!isSupportedStoreVersion(header.version)){
        fail(error, QStringLiteral("неподдерживаемая версия заголовка: ожидается %1").arg(BinaryLayout::formatVersion));
        return {};
    }
    if (header.reserved != 0){
        fail(error, QStringLiteral("резервное поле должно быть нулевым"));
        return {};
    }

    QByteArray result;
    result.reserve(BinaryLayout::headerSize);
    QDataStream out(&result, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);

    const QByteArray signature = header.signature.toUtf8();
    out.writeRawData(signature.constData(), BinaryLayout::signatureSize);
    out << header.version;
    out << header.reserved;
    out << header.recordCount;

    if (out.status() != QDataStream::Ok || result.size() != BinaryLayout::headerSize){
        fail(error, QStringLiteral("ошибка записи заголовка"));
        return {};
    }
    return result;
}

bool decodeHeader(const QByteArray &data, FileHeader *header, QString *error){
    if (data.size() != BinaryLayout::headerSize){
        return fail(error, QStringLiteral("неверная длина заголовка"));
    }

    QDataStream in(data);
    in.setByteOrder(QDataStream::LittleEndian);

    QByteArray rawSignature(BinaryLayout::signatureSize, Qt::Uninitialized);
    in.readRawData(rawSignature.data(), BinaryLayout::signatureSize);
    if (in.status() != QDataStream::Ok){
        return fail(error, QStringLiteral("не удалось прочитать сигнатуру"));
    }

    const QString signature = QString::fromLatin1(rawSignature);
    if (!isKnownSignature(signature)){
        return fail(error, QStringLiteral("неподдерживаемая сигнатура"));
    }

    FileHeader decoded;
    decoded.signature = signature;
    in >> decoded.version;
    in >> decoded.reserved;
    in >> decoded.recordCount;

    if (in.status() != QDataStream::Ok){
        return fail(error, QStringLiteral("не удалось прочитать числовые поля заголовка"));
    }
    if (!isSupportedStoreVersion(decoded.version)){
        if (decoded.version == 1){
            return fail(error, QStringLiteral("формат версии 1 не поддерживается: сохраните резервную копию и выполните миграцию"));
        }
        return fail(error, QStringLiteral("неподдерживаемая версия заголовка: %1").arg(decoded.version));
    }
    if (decoded.reserved != 0){
        return fail(error, QStringLiteral("резервное поле должно быть нулевым"));
    }

    *header = decoded;
    return true;
}

QByteArray encodeRecord(const CaseRecord &record, QString *error){
    const ValidationResult validation = validateCase(record);
    if (!validation.ok()){
        fail(error, validation.firstMessage());
        return {};
    }

    QByteArray result;
    result.reserve(BinaryLayout::recordSize);
    QDataStream out(&result, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);

    if (!writeFixedString(out, normalizeKey(record.key), BinaryLayout::keySize, QStringLiteral("key"), error)){
        return {};
    }
    if (!writeFixedString(out, record.title, BinaryLayout::titleSize, QStringLiteral("title"), error)){
        return {};
    }
    if (!writeFixedString(out, record.theme, BinaryLayout::themeSize, QStringLiteral("theme"), error)){
        return {};
    }
    out << record.difficulty;
    if (!writeFixedString(out, record.situation, BinaryLayout::situationSize, QStringLiteral("situation"), error)){
        return {};
    }
    out << record.stageCount;

    for (int stageIndex = 0; stageIndex < 3; ++stageIndex){
        const Stage &stage = record.stages[static_cast<quint8>(stageIndex)];
        if (!writeFixedString(out, stage.text, BinaryLayout::stageTextSize, QStringLiteral("stages[%1].text").arg(stageIndex), error)){
            return {};
        }
        for (int optionIndex = 0; optionIndex < 3; ++optionIndex){
            const Option &option = stage.options[static_cast<quint8>(optionIndex)];
            const QString optionPrefix = QStringLiteral("stages[%1].options[%2]").arg(stageIndex).arg(optionIndex);
            if (!writeFixedString(out, option.text, BinaryLayout::optionTextSize, QStringLiteral("%1.text").arg(optionPrefix), error)){
                return {};
            }
            out << option.points;
            if (!writeFixedString(out, option.consequence, BinaryLayout::consequenceSize, QStringLiteral("%1.consequence").arg(optionPrefix), error)){
                return {};
            }
            if (!writeFixedString(out, option.explanation, BinaryLayout::explanationSize, QStringLiteral("%1.explanation").arg(optionPrefix), error)){
                return {};
            }
        }
    }

    out << record.progress.attempts;
    out << record.progress.lastScore;
    out << record.progress.bestPercent;
    out << record.progress.completed;
    for (int index = 0; index < 3; ++index){
        out << record.progress.chosenOptions[static_cast<quint8>(index)];
    }

    if (out.status() != QDataStream::Ok || result.size() != BinaryLayout::recordSize){
        fail(error, QStringLiteral("ошибка записи записи"));
        return {};
    }
    return result;
}

bool decodeRecord(const QByteArray &data, CaseRecord *record, QString *error){
    return decodeRecordForVersion(data, BinaryLayout::formatVersion, record, error);
}

bool decodeRecordForVersion(const QByteArray &data, quint16 version, CaseRecord *record, QString *error){
    if (!isSupportedStoreVersion(version)){
        return fail(error, QStringLiteral("неподдерживаемая версия формата записи: %1").arg(version));
    }
    const RecordLayout layout = layoutForVersion(version);
    if (data.size() != layout.recordSize){
        return fail(error, QStringLiteral("неверная длина записи"));
    }

    QDataStream in(data);
    in.setByteOrder(QDataStream::LittleEndian);

    CaseRecord decoded;

    if (!readFixedString(in, layout.keySize, QStringLiteral("key"), &decoded.key, error)){
        return false;
    }
    if (!readFixedString(in, layout.titleSize, QStringLiteral("title"), &decoded.title, error)){
        return false;
    }
    if (!readFixedString(in, layout.themeSize, QStringLiteral("theme"), &decoded.theme, error)){
        return false;
    }
    in >> decoded.difficulty;
    if (!readFixedString(in, layout.situationSize, QStringLiteral("situation"), &decoded.situation, error)){
        return false;
    }
    in >> decoded.stageCount;

    for (int stageIndex = 0; stageIndex < 3; ++stageIndex){
        Stage &stage = decoded.stages[static_cast<quint8>(stageIndex)];
        if (!readFixedString(in,
                             layout.stageTextSize,
                             QStringLiteral("stages[%1].text").arg(stageIndex),
                             &stage.text, error)){
            return false;
        }
        for (int optionIndex = 0; optionIndex < 3; ++optionIndex){
            Option &option = stage.options[static_cast<quint8>(optionIndex)];
            const QString optionPrefix = QStringLiteral("stages[%1].options[%2]").arg(stageIndex).arg(optionIndex);
            if (!readFixedString(in,
                                 layout.optionTextSize,
                                 QStringLiteral("%1.text").arg(optionPrefix),
                                 &option.text, error)){
                return false;
            }
            in >> option.points;
            if (!readFixedString(in, layout.consequenceSize,
                                 QStringLiteral("%1.consequence").arg(optionPrefix),
                                 &option.consequence, error)){
                return false;
            }
            if (!readFixedString(in, layout.explanationSize,
                                 QStringLiteral("%1.explanation").arg(optionPrefix),
                                 &option.explanation, error)){
                return false;
            }
        }
    }

    in >> decoded.progress.attempts;
    in >> decoded.progress.lastScore;
    in >> decoded.progress.bestPercent;
    in >> decoded.progress.completed;
    for (int index = 0; index < 3; ++index){
        in >> decoded.progress.chosenOptions[static_cast<quint8>(index)];
    }

    if (in.status() != QDataStream::Ok){
        return fail(error, QStringLiteral("не удалось прочитать запись полностью"));
    }

    const ValidationResult validation = validateCase(decoded);
    if (!validation.ok()){
        return fail(error, validation.firstMessage());
    }

    *record = decoded;
    return true;
}

} // namespace game