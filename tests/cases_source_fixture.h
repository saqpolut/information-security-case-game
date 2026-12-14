#ifndef TESTS_CASES_SOURCE_FIXTURE_H
#define TESTS_CASES_SOURCE_FIXTURE_H

#include "tools/cases_source_reader.h"

#include <QString>
#include <QVector>

#ifndef GAME_CASES_SOURCE
#error "GAME_CASES_SOURCE must point to cases_source.md"
#endif

namespace testfixture {

// Test wrapper around the shared reader used by the seed utility.
inline bool loadSourceCases(QVector<game::CaseRecord> *cases, QString *error)
{
    return game::tools::loadSourceCases(QStringLiteral(GAME_CASES_SOURCE), cases, error);
}

} // namespace testfixture

#endif // TESTS_CASES_SOURCE_FIXTURE_H
