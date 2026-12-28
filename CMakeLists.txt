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
    src/GerberParser/GerberDocument.cpp src/GerberParser/GerberDocument.h)
add_library(Gerber::Parser ALIAS GerberParser)
target_include_directories(GerberParser SYSTEM PRIVATE
    "${core}" "${core}/engine" "${core}/gerber_parser")

add_library(ExcellonParser STATIC
    src/ExcellonParser/ExcellonParser.cpp src/ExcellonParser/ExcellonParser.h
    src/ExcellonParser/DrillDocument.cpp src/ExcellonParser/DrillDocument.h)
add_library(Gerber::Excellon ALIAS ExcellonParser)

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
