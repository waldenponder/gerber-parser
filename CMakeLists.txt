cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND POLICY CMP0141)
    cmake_policy(SET CMP0141 NEW)
    if(NOT DEFINED CMAKE_MSVC_DEBUG_INFORMATION_FORMAT)
        set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")
    endif()
    set(CMAKE_TRY_COMPILE_CONFIGURATION Release)
endif()
project(gerber-parser LANGUAGES CXX)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    include(CTest)
    set(gerber_test_default ${BUILD_TESTING})
else()
    set(gerber_test_default OFF)
endif()
option(GERBER_BUILD_TESTS "Build document regression tests" ${gerber_test_default})
set(CLIPPER2_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../Clipper2" CACHE PATH "Clipper2 source checkout")
configure_file(LICENSE "${CMAKE_BINARY_DIR}/gerber-parser-LICENSE.txt" COPYONLY)

if(NOT TARGET Clipper2::Clipper2)
    set(clipper_dir "${CLIPPER2_ROOT}/CPP/Clipper2Lib")
    if(NOT EXISTS "${clipper_dir}/src/clipper.triangulation.cpp")
        message(FATAL_ERROR "Set CLIPPER2_ROOT to a Clipper2 2.0.1 source checkout")
    endif()
    add_library(GerberClipper2 STATIC
        "${clipper_dir}/src/clipper.engine.cpp"
        "${clipper_dir}/src/clipper.offset.cpp"
        "${clipper_dir}/src/clipper.rectclip.cpp"
        "${clipper_dir}/src/clipper.triangulation.cpp")
    target_include_directories(GerberClipper2 SYSTEM PUBLIC "${clipper_dir}/include")
    target_compile_features(GerberClipper2 PUBLIC cxx_std_17)
    add_library(Clipper2::Clipper2 ALIAS GerberClipper2)
endif()

set(core "${CMAKE_CURRENT_SOURCE_DIR}/src/parser/src")
file(GLOB_RECURSE parser_sources CONFIGURE_DEPENDS
    "${core}/gerber_parser/*.cpp" "${core}/log/*.cpp")
add_library(GerberParser STATIC ${parser_sources}
    src/GerberParser/BoardOutline.cpp
    src/GerberParser/GerberDocument.cpp src/GerberParser/GerberDocument.h)
add_library(Gerber::Parser ALIAS GerberParser)
target_include_directories(GerberParser SYSTEM PRIVATE
    "${core}" "${core}/engine" "${core}/gerber_parser")

add_library(ExcellonParser STATIC
    src/ExcellonParser/ExcellonParser.cpp src/ExcellonParser/ExcellonParser.h
    src/ExcellonParser/DrillDocument.cpp src/ExcellonParser/DrillDocument.h)
add_library(Gerber::Excellon ALIAS ExcellonParser)

find_package(Threads REQUIRED)
add_library(GerberBatch STATIC src/BatchParser/BatchParser.h src/BatchParser/BatchParser.cpp)
add_library(Gerber::Batch ALIAS GerberBatch)
target_include_directories(GerberBatch PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/BatchParser")
target_link_libraries(GerberBatch PUBLIC Gerber::Parser Gerber::Excellon Threads::Threads)

if(GERBER_BUILD_TESTS)
    enable_testing()
endif()
foreach(lib IN ITEMS GerberParser ExcellonParser)
    target_include_directories(${lib} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/${lib}")
    target_compile_features(${lib} PUBLIC cxx_std_17)
    target_link_libraries(${lib} PUBLIC Clipper2::Clipper2)
    if(MSVC)
        target_compile_options(${lib} PRIVATE /utf-8)
    endif()
    if(GERBER_BUILD_TESTS)
        add_executable(${lib}Test tests/Test${lib}/main.cpp)
        target_link_libraries(${lib}Test PRIVATE ${lib})
        add_test(NAME ${lib}Test COMMAND ${lib}Test)
    endif()
endforeach()

if(GERBER_BUILD_TESTS)
    # Timing depends on the host. Keep the benchmark out of the default test run.
    add_executable(GerberBenchmark EXCLUDE_FROM_ALL tests/TestBatchParser/benchmark.cpp)
    target_link_libraries(GerberBenchmark PRIVATE Gerber::Batch)
    target_compile_definitions(GerberBenchmark PRIVATE
        FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/test_data/gerber/gerber_files")

    add_executable(GerberBatchTest tests/TestBatchParser/main.cpp)
    target_link_libraries(GerberBatchTest PRIVATE Gerber::Batch)
    target_compile_definitions(GerberBatchTest PRIVATE
        FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/test_data/gerber/gerber_files"
        DRILL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/test_data/excellon")
    add_test(NAME Gerber.Batch COMMAND GerberBatchTest)

    add_executable(ExcellonCompatibilityTest tests/TestExcellonParser/compatibility.cpp)
    target_link_libraries(ExcellonCompatibilityTest PRIVATE Gerber::Excellon)
    target_compile_definitions(ExcellonCompatibilityTest PRIVATE
        DRILL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/test_data/excellon")
    add_test(NAME Excellon.Compatibility COMMAND ExcellonCompatibilityTest)

    add_executable(ExcellonCompensationTest tests/TestExcellonParser/compensation.cpp)
    target_link_libraries(ExcellonCompensationTest PRIVATE Gerber::Excellon)
    add_test(NAME Excellon.Compensation COMMAND ExcellonCompensationTest)

    add_executable(GerberNegativeTest tests/TestGerberParser/negative.cpp)
    target_link_libraries(GerberNegativeTest PRIVATE Gerber::Parser)
    target_compile_definitions(GerberNegativeTest PRIVATE
        FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/test_data/gerber/gerber_files")
    add_test(NAME Gerber.Negative COMMAND GerberNegativeTest)

    add_executable(GerberGeometryTest tests/TestGerberParser/geometry.cpp)
    target_link_libraries(GerberGeometryTest PRIVATE Gerber::Parser)
    include(tests/TestGerberParser/geometry.cmake)

    add_executable(GerberFeatureTest tests/TestGerberParser/features.cpp)
    target_link_libraries(GerberFeatureTest PRIVATE Gerber::Parser Gerber::Excellon)
    target_compile_definitions(GerberFeatureTest PRIVATE
        FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/test_data/gerber/gerber_files")
    foreach(case IN ITEMS Composition X2 Features Deferred Arcs Coordinates Macro)
        add_test(NAME Gerber.${case} COMMAND GerberFeatureTest ${case})
    endforeach()
endif()
