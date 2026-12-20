cmake_minimum_required(VERSION 3.16)

project(game VERSION 0.1 LANGUAGES CXX)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets Network)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets Core Test Network)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)

set(PROJECT_SOURCES
        main.cpp
        mainwindow.cpp
        mainwindow.h
        mainwindow.ui
        ui/analysisdialog.cpp
        ui/analysisdialog.h
        ui/authdialog.cpp
        ui/authdialog.h
        ui/caseadddialog.cpp
        ui/caseadddialog.h
        ui/gamedialog.cpp
        ui/gamedialog.h
        ui/historydialog.cpp
        ui/historydialog.h
        ui/optionshuffle.h
)

if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
    qt_add_executable(game
        MANUAL_FINALIZATION
        ${PROJECT_SOURCES}
    )

else()
    if(ANDROID)
        add_library(game SHARED
            ${PROJECT_SOURCES}
        )
    else()
        add_executable(game
            ${PROJECT_SOURCES}
        )
    endif()
endif()

target_link_libraries(game PRIVATE Qt${QT_VERSION_MAJOR}::Widgets)

add_library(core STATIC
    analysis/attemptreport.cpp
    core/models.cpp
    core/validation.cpp
    core/gameplay.cpp
    io/binarycodec.cpp
    storage/casestore.cpp
    storage/query.cpp
    storage/selectedstore.cpp
    storage/attempthistory.cpp
    storage/builtincasestate.cpp
    security/dataprotection.cpp
    auth/credentials.cpp
    auth/authflow.cpp
    ui/caseview.cpp
    ui/caseeditor.cpp
)
target_include_directories(core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(core PUBLIC Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Network OpenSSL::Crypto)

set(CASES_RESOURCE ${CMAKE_CURRENT_SOURCE_DIR}/resources/cases.qrc)
if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
    qt_add_resources(cases_resources ${CASES_RESOURCE})
else()
    qt5_add_resources(CASES_RES_SOURCES ${CASES_RESOURCE})
endif()

target_sources(game PRIVATE ${CASES_RES_SOURCES} ${cases_resources})
target_link_libraries(game PRIVATE core seedcases)

add_library(seedcases STATIC
    tools/cases_source_reader.h
    tools/seedcases.cpp
    tools/seedcases.h
)
target_link_libraries(seedcases PUBLIC core)

add_executable(seed_cases
    tools/seed_cases_main.cpp
)
target_link_libraries(seed_cases PRIVATE seedcases)
target_compile_definitions(seed_cases PRIVATE
    GAME_CASES_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}/cases_source.md")

enable_testing()
add_executable(validation_tests
    tests/validation_tests.cpp
)
target_link_libraries(validation_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME validation_tests COMMAND validation_tests)

add_executable(binarycodec_tests
    tests/binarycodec_tests.cpp
)
target_link_libraries(binarycodec_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
target_compile_definitions(binarycodec_tests PRIVATE
    GAME_CASES_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}/cases_source.md")
add_test(NAME binarycodec_tests COMMAND binarycodec_tests)

add_executable(casestore_tests
    tests/casestore_tests.cpp
)
target_link_libraries(casestore_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
target_compile_definitions(casestore_tests PRIVATE
    GAME_CASES_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}/cases_source.md")
add_test(NAME casestore_tests COMMAND casestore_tests)

add_executable(query_selected_tests
    tests/query_selected_tests.cpp
)
target_link_libraries(query_selected_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME query_selected_tests COMMAND query_selected_tests)

add_executable(credentials_tests
    tests/credentials_tests.cpp
)
target_link_libraries(credentials_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME credentials_tests COMMAND credentials_tests)

add_executable(authflow_tests
    tests/authflow_tests.cpp
)
target_link_libraries(authflow_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME authflow_tests COMMAND authflow_tests)

add_executable(caseview_tests
    tests/caseview_tests.cpp
)
target_link_libraries(caseview_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME caseview_tests COMMAND caseview_tests)

add_executable(caseeditor_tests
    tests/caseeditor_tests.cpp
)
target_link_libraries(caseeditor_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME caseeditor_tests COMMAND caseeditor_tests)

add_executable(gameplay_tests
    tests/gameplay_tests.cpp
)
target_link_libraries(gameplay_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME gameplay_tests COMMAND gameplay_tests)

add_executable(gamedialog_tests
    tests/gamedialog_tests.cpp
    ui/gamedialog.cpp
    ui/gamedialog.h
    ui/optionshuffle.h
)
target_link_libraries(gamedialog_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME gamedialog_tests COMMAND gamedialog_tests)

add_executable(attempthistory_tests
    tests/attempthistory_tests.cpp
)
target_link_libraries(attempthistory_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME attempthistory_tests COMMAND attempthistory_tests)

add_executable(historydialog_tests
    tests/historydialog_tests.cpp
    ui/historydialog.cpp
    ui/historydialog.h
)
target_link_libraries(historydialog_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME historydialog_tests COMMAND historydialog_tests)

add_executable(attemptreport_tests
    tests/attemptreport_tests.cpp
)
target_link_libraries(attemptreport_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME attemptreport_tests COMMAND attemptreport_tests)

add_executable(analysisdialog_tests
    tests/analysisdialog_tests.cpp
    ui/analysisdialog.cpp
    ui/analysisdialog.h
)
target_link_libraries(analysisdialog_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME analysisdialog_tests COMMAND analysisdialog_tests)

add_executable(mainwindow_tests
    tests/mainwindow_tests.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    ui/analysisdialog.cpp
    ui/analysisdialog.h
    ui/authdialog.cpp
    ui/authdialog.h
    ui/caseadddialog.cpp
    ui/caseadddialog.h
    ui/gamedialog.cpp
    ui/gamedialog.h
    ui/historydialog.cpp
    ui/historydialog.h
)
target_link_libraries(mainwindow_tests PRIVATE core seedcases Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME mainwindow_tests COMMAND mainwindow_tests)

add_executable(dataprotection_tests
    tests/dataprotection_tests.cpp
)
target_link_libraries(dataprotection_tests PRIVATE core Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Test)
add_test(NAME dataprotection_tests COMMAND dataprotection_tests)

add_executable(seedcases_tests
    tests/seedcases_tests.cpp
)
target_link_libraries(seedcases_tests PRIVATE seedcases Qt${QT_VERSION_MAJOR}::Test)
target_compile_definitions(seedcases_tests PRIVATE
    GAME_CASES_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}/cases_source.md")
add_test(NAME seedcases_tests COMMAND seedcases_tests)

if(${QT_VERSION} VERSION_LESS 6.1.0)
  set(BUNDLE_ID_OPTION MACOSX_BUNDLE_GUI_IDENTIFIER com.example.game)
endif()
set_target_properties(game PROPERTIES
    ${BUNDLE_ID_OPTION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
    OUTPUT_NAME infosec-cases-bin
)

if(QT_VERSION_MAJOR EQUAL 6)
    qt_finalize_executable(game)
endif()
