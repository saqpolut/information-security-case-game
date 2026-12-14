#ifndef IO_BINARYCODEC_H
#define IO_BINARYCODEC_H

#include <QByteArray>
#include <QString>

#include "core/models.h"

namespace game{

namespace BinaryLayout{
constexpr quint16 formatVersion = 3;
constexpr int headerSize = 12;
constexpr int recordSize = 12680;
constexpr int contentSize = 12669;
constexpr int progressSize = 11;
constexpr int stageSize = 3718;
constexpr int optionSize = 1090;

constexpr int signatureOffset = 0;
constexpr int signatureSize = 4;
constexpr int versionOffset = 4;
constexpr int reservedOffset = 6;
constexpr int recordCountOffset = 8;

constexpr int keyOffset = 0;
constexpr int keySize = 9;
constexpr int titleOffset = 9;
constexpr int titleSize = 64;
constexpr int themeOffset = 73;
constexpr int themeSize = 32;
constexpr int difficultyOffset = 105;
constexpr int situationOffset = 106;
constexpr int situationSize = 1408;
constexpr int stageCountOffset = 1514;
constexpr int firstStageOffset = 1515;
constexpr int stageTextSize = 448;
constexpr int optionTextSize = 384;
constexpr int consequenceSize = 320;
constexpr int explanationSize = 384;
constexpr int progressOffset = 12669;

static_assert(contentSize + progressSize == recordSize, "record layout mismatch");
static_assert(keyOffset + keySize == titleOffset, "key layout mismatch");
static_assert(titleOffset + titleSize == themeOffset, "title layout mismatch");
static_assert(themeOffset + themeSize == difficultyOffset, "theme layout mismatch");
static_assert(difficultyOffset + 1 == situationOffset, "difficulty layout mismatch");
static_assert(situationOffset + situationSize == stageCountOffset, "situation layout mismatch");
static_assert(stageCountOffset + 1 == firstStageOffset, "stage count layout mismatch");
static_assert(firstStageOffset + 3 * stageSize == progressOffset, "stage layout mismatch");
static_assert(optionSize == optionTextSize + 2 + consequenceSize + explanationSize, "option layout mismatch");
static_assert(stageSize == stageTextSize + 3 * optionSize, "stage size mismatch");
static_assert(progressOffset + progressSize == recordSize, "progress layout mismatch");
} // namespace BinaryLayout

namespace BinaryLayoutV2{
constexpr quint16 formatVersion = 2;
constexpr int headerSize = 12;
constexpr int recordSize = 6408;
constexpr int contentSize = 6397;
constexpr int progressSize = 11;
constexpr int stageSize = 1862;
constexpr int optionSize = 546;

constexpr int keySize = 9;
constexpr int titleSize = 64;
constexpr int themeSize = 32;
constexpr int situationSize = 704;
constexpr int stageTextSize = 224;
constexpr int optionTextSize = 192;
constexpr int consequenceSize = 160;
constexpr int explanationSize = 192;
constexpr int progressOffset = 6397;

static_assert(contentSize + progressSize == recordSize, "v2 record layout mismatch");
static_assert(stageSize == stageTextSize + 3 * optionSize, "v2 stage size mismatch");
static_assert(optionSize == optionTextSize + 2 + consequenceSize + explanationSize, "v2 option layout mismatch");
} // namespace BinaryLayoutV2

struct FileHeader{
    QString signature;
    quint16 version = BinaryLayout::formatVersion;
    quint16 reserved = 0;
    quint32 recordCount = 0;
};

inline bool isSupportedStoreVersion(quint16 version){
    return version == BinaryLayout::formatVersion || version == BinaryLayoutV2::formatVersion;
}

inline int recordSizeForVersion(quint16 version){
    return version == BinaryLayoutV2::formatVersion ? BinaryLayoutV2::recordSize : BinaryLayout::recordSize;
}

inline qint64 plainPayloadSizeFor(quint16 version, quint32 recordCount){
    return static_cast<qint64>(BinaryLayout::headerSize)
           + static_cast<qint64>(recordCount) * recordSizeForVersion(version);
}

QByteArray encodeHeader(const FileHeader &header, QString *error = nullptr);
bool decodeHeader(const QByteArray &data, FileHeader *header, QString *error = nullptr);

QByteArray encodeRecord(const CaseRecord &record, QString *error = nullptr);
bool decodeRecord(const QByteArray &data, CaseRecord *record, QString *error = nullptr);
bool decodeRecordForVersion(const QByteArray &data, quint16 version, CaseRecord *record, QString *error = nullptr);

} // namespace game

#endif // IO_BINARYCODEC_H