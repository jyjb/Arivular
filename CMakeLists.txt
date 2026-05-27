cmake_minimum_required(VERSION 3.16)
project(Arivular VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ── Route all compiled outputs into build/ ─────────────────────────────────
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# ── Build options ─────────────────────────────────────────────────────────
option(ARIVULAR_WITH_SORPAYIR "Link against SORPAYIR.dll vocabulary manager" OFF)
option(ARIVULAR_WITH_THARAVU  "Link against THARAVU.dll data layer"          OFF)
option(ARIVULAR_WITH_SORKUVAI "Link against Sorkuvai.dll vocabulary engine"  OFF)
option(ARIVULAR_WITH_POROOL   "Link against Porool.dll context retrieval"    OFF)
option(ARIVULAR_WITH_KANIPPU      "Link against KANNIPPU.dll sequence encoder"    OFF)
option(ARIVULAR_WITH_MADHIPOROOL  "Link against MADHIPOROOL.dll validation cortex" OFF)
option(ARIVULAR_WITH_AARIVAALAN  "Link against AARIVAALAN.dll semantic enrichment" OFF)
option(ARIVULAR_WITH_SORPOROOL   "Link against SORPOROOL.dll document cognition"   OFF)
option(ARIVULAR_BUILD_TESTS       "Build the test executables"                     ON)
option(ARIVULAR_BUILD_DEMO    "Build the demo executables"                   ON)
option(ARIVULAR_BUILD_SHARED  "Build Arivular as a shared library (DLL/so)" ON)

# ── Dependency search roots ───────────────────────────────────────────────
set(SORPAYIR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../SORPAYIR" CACHE PATH "SORPAYIR repo root")
set(THARAVU_DIR  "${CMAKE_CURRENT_SOURCE_DIR}/../Tharavu"  CACHE PATH "Tharavu repo root")
set(SORKUVAI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Sorkuvai" CACHE PATH "Sorkuvai repo root")
set(POROOL_DIR   "${CMAKE_CURRENT_SOURCE_DIR}/../Porool"   CACHE PATH "Porool repo root")
set(KANNIPPU_DIR    "${CMAKE_CURRENT_SOURCE_DIR}/../KANNIPPU"    CACHE PATH "KANNIPPU repo root")
set(MADHIPOROOL_DIR  "${CMAKE_CURRENT_SOURCE_DIR}/../MADHIPOROOL"  CACHE PATH "MADHIPOROOL repo root")
set(AARIVAALAN_DIR   "${CMAKE_CURRENT_SOURCE_DIR}/../AARIVAALAN"   CACHE PATH "AARIVAALAN repo root")
set(SORPOROOL_DIR    "${CMAKE_CURRENT_SOURCE_DIR}/../SORPOROOL"    CACHE PATH "SORPOROOL repo root")

# ── Imported target: SORPAYIR ─────────────────────────────────────────────
if(ARIVULAR_WITH_SORPAYIR)
    if(WIN32)
        set(_SP_IMPLIB "${SORPAYIR_DIR}/build/libsorpayir.a")
        set(_SP_DLL    "${SORPAYIR_DIR}/build/sorpayir.dll")
    else()
        set(_SP_IMPLIB "${SORPAYIR_DIR}/build/libsorpayir.so")
        set(_SP_DLL    "${SORPAYIR_DIR}/build/libsorpayir.so")
    endif()

    if(NOT EXISTS "${_SP_IMPLIB}")
        message(WARNING "SORPAYIR library not found at ${_SP_IMPLIB}. Disabling ARIVULAR_WITH_SORPAYIR.")
        set(ARIVULAR_WITH_SORPAYIR OFF)
    else()
        add_library(sorpayir SHARED IMPORTED)
        set_target_properties(sorpayir PROPERTIES
            IMPORTED_IMPLIB               "${_SP_IMPLIB}"
            IMPORTED_LOCATION             "${_SP_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${SORPAYIR_DIR}/src/include"
        )
        message(STATUS "SORPAYIR found: ${_SP_IMPLIB}")
    endif()
endif()

# ── Imported target: Tharavu ──────────────────────────────────────────────
if(ARIVULAR_WITH_THARAVU)
    if(WIN32)
        set(_TH_IMPLIB "${THARAVU_DIR}/build/libtharavu_dll.a")
        set(_TH_DLL    "${THARAVU_DIR}/build/tharavu.dll")
    else()
        set(_TH_IMPLIB "${THARAVU_DIR}/build/libtharavu.so")
        set(_TH_DLL    "${THARAVU_DIR}/build/libtharavu.so")
    endif()

    if(NOT EXISTS "${_TH_IMPLIB}")
        message(WARNING "Tharavu library not found at ${_TH_IMPLIB}. Disabling ARIVULAR_WITH_THARAVU.")
        set(ARIVULAR_WITH_THARAVU OFF)
    else()
        add_library(tharavu SHARED IMPORTED)
        set_target_properties(tharavu PROPERTIES
            IMPORTED_IMPLIB               "${_TH_IMPLIB}"
            IMPORTED_LOCATION             "${_TH_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${THARAVU_DIR}/src/include"
        )
        message(STATUS "Tharavu found: ${_TH_IMPLIB}")
    endif()
endif()

# ── Imported target: Sorkuvai ─────────────────────────────────────────────
if(ARIVULAR_WITH_SORKUVAI)
    if(WIN32)
        set(_SK_IMPLIB "${SORKUVAI_DIR}/build/libsorkuvai_dll.a")
        set(_SK_DLL    "${SORKUVAI_DIR}/build/sorkuvai.dll")
    else()
        set(_SK_IMPLIB "${SORKUVAI_DIR}/build/libsorkuvai.so")
        set(_SK_DLL    "${SORKUVAI_DIR}/build/libsorkuvai.so")
    endif()

    if(NOT EXISTS "${_SK_IMPLIB}")
        message(WARNING "Sorkuvai import library not found at ${_SK_IMPLIB}. Disabling ARIVULAR_WITH_SORKUVAI.")
        set(ARIVULAR_WITH_SORKUVAI OFF)
    else()
        add_library(sorkuvai SHARED IMPORTED)
        set_target_properties(sorkuvai PROPERTIES
            IMPORTED_IMPLIB               "${_SK_IMPLIB}"
            IMPORTED_LOCATION             "${_SK_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${SORKUVAI_DIR}/src/include"
        )
        message(STATUS "Sorkuvai found: ${_SK_IMPLIB}")
    endif()
endif()

# ── Imported target: Porool ───────────────────────────────────────────────
if(ARIVULAR_WITH_POROOL)
    if(WIN32)
        set(_PR_IMPLIB "${POROOL_DIR}/build/libporool.a")
        set(_PR_DLL    "${POROOL_DIR}/build/porool.dll")
    else()
        set(_PR_IMPLIB "${POROOL_DIR}/build/libporool.so")
        set(_PR_DLL    "${POROOL_DIR}/build/libporool.so")
    endif()

    if(NOT EXISTS "${_PR_IMPLIB}")
        message(WARNING "Porool import library not found at ${_PR_IMPLIB}. Disabling ARIVULAR_WITH_POROOL.")
        set(ARIVULAR_WITH_POROOL OFF)
    else()
        add_library(porool SHARED IMPORTED)
        set_target_properties(porool PROPERTIES
            IMPORTED_IMPLIB               "${_PR_IMPLIB}"
            IMPORTED_LOCATION             "${_PR_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${POROOL_DIR}/src/include"
        )
        message(STATUS "Porool found: ${_PR_IMPLIB}")
    endif()
endif()

# ── Imported target: KANNIPPU ─────────────────────────────────────────────
if(ARIVULAR_WITH_KANIPPU)
    if(WIN32)
        set(_KN_IMPLIB "${KANNIPPU_DIR}/build/libkannippu.dll.a")
        set(_KN_DLL    "${KANNIPPU_DIR}/build/kannippu.dll")
    else()
        set(_KN_IMPLIB "${KANNIPPU_DIR}/build/libkannippu.so")
        set(_KN_DLL    "${KANNIPPU_DIR}/build/libkannippu.so")
    endif()

    if(NOT EXISTS "${_KN_IMPLIB}")
        message(WARNING "KANNIPPU library not found at ${_KN_IMPLIB}. Disabling ARIVULAR_WITH_KANIPPU.")
        set(ARIVULAR_WITH_KANIPPU OFF)
    else()
        add_library(kannippu SHARED IMPORTED)
        set_target_properties(kannippu PROPERTIES
            IMPORTED_IMPLIB               "${_KN_IMPLIB}"
            IMPORTED_LOCATION             "${_KN_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${KANNIPPU_DIR}/src/include"
        )
        message(STATUS "KANNIPPU found: ${_KN_IMPLIB}")
    endif()
endif()

# ── Imported target: MADHIPOROOL ─────────────────────────────────────────
if(ARIVULAR_WITH_MADHIPOROOL)
    if(WIN32)
        set(_MP_IMPLIB "${MADHIPOROOL_DIR}/build/libmadhiporool.dll.a")
        set(_MP_DLL    "${MADHIPOROOL_DIR}/build/madhiporool.dll")
    else()
        set(_MP_IMPLIB "${MADHIPOROOL_DIR}/build/libmadhiporool.so")
        set(_MP_DLL    "${MADHIPOROOL_DIR}/build/libmadhiporool.so")
    endif()

    if(NOT EXISTS "${_MP_IMPLIB}")
        message(WARNING "MADHIPOROOL library not found at ${_MP_IMPLIB}. Disabling ARIVULAR_WITH_MADHIPOROOL.")
        set(ARIVULAR_WITH_MADHIPOROOL OFF)
    else()
        add_library(madhiporool SHARED IMPORTED)
        set_target_properties(madhiporool PROPERTIES
            IMPORTED_IMPLIB               "${_MP_IMPLIB}"
            IMPORTED_LOCATION             "${_MP_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${MADHIPOROOL_DIR}/src/include"
        )
        message(STATUS "MADHIPOROOL found: ${_MP_IMPLIB}")
    endif()
endif()

# ── Imported target: AARIVAALAN ──────────────────────────────────────────
if(ARIVULAR_WITH_AARIVAALAN)
    if(WIN32)
        if(MSVC)
            set(_AV_IMPLIB "${AARIVAALAN_DIR}/build/Release/aarivaalan.lib")
            set(_AV_DLL    "${AARIVAALAN_DIR}/build/Release/aarivaalan.dll")
        else()
            # MinGW: DLL and import library in build/ root
            set(_AV_IMPLIB "${AARIVAALAN_DIR}/build/libaarivaalan.dll.a")
            set(_AV_DLL    "${AARIVAALAN_DIR}/build/libaarivaalan.dll")
        endif()
    else()
        set(_AV_IMPLIB "${AARIVAALAN_DIR}/build/libaarivaalan.so")
        set(_AV_DLL    "${AARIVAALAN_DIR}/build/libaarivaalan.so")
    endif()

    if(NOT EXISTS "${_AV_IMPLIB}")
        message(WARNING "AARIVAALAN library not found at ${_AV_IMPLIB}. Disabling ARIVULAR_WITH_AARIVAALAN.")
        set(ARIVULAR_WITH_AARIVAALAN OFF)
    else()
        add_library(aarivaalan SHARED IMPORTED)
        set_target_properties(aarivaalan PROPERTIES
            IMPORTED_IMPLIB               "${_AV_IMPLIB}"
            IMPORTED_LOCATION             "${_AV_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${AARIVAALAN_DIR}/src/include"
        )
        message(STATUS "AARIVAALAN found: ${_AV_IMPLIB}")
    endif()
endif()

# ── Imported target: SORPOROOL ───────────────────────────────────────────
if(ARIVULAR_WITH_SORPOROOL)
    if(WIN32)
        set(_SPC_IMPLIB "${SORPOROOL_DIR}/build/libsorporool.dll.a")
        set(_SPC_DLL    "${SORPOROOL_DIR}/build/sorporool.dll")
    else()
        set(_SPC_IMPLIB "${SORPOROOL_DIR}/build/libsorporool.so")
        set(_SPC_DLL    "${SORPOROOL_DIR}/build/libsorporool.so")
    endif()

    if(NOT EXISTS "${_SPC_IMPLIB}")
        message(WARNING "SORPOROOL library not found at ${_SPC_IMPLIB}. Disabling ARIVULAR_WITH_SORPOROOL.")
        set(ARIVULAR_WITH_SORPOROOL OFF)
    else()
        add_library(sorporool SHARED IMPORTED)
        set_target_properties(sorporool PROPERTIES
            IMPORTED_IMPLIB               "${_SPC_IMPLIB}"
            IMPORTED_LOCATION             "${_SPC_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${SORPOROOL_DIR}/src/include"
        )
        message(STATUS "SORPOROOL found: ${_SPC_IMPLIB}")
    endif()
endif()

# ── Arivular library sources ──────────────────────────────────────────────
set(ARI_SOURCES
    src/cognitive_core.c
    src/language_detector.c
    src/sorpayir_coordinator.c
    src/tharavu_coordinator.c
    src/context_coordinator.c
    src/vocabulary_coordinator.c
    src/transformation_coordinator.c
    src/reasoning_engine.c
    src/planning_engine.c
    src/response_generator.c
    src/memory_manager.c
    src/scheduler.c
    src/logger.c
    src/ari_contract.c
    src/ari_crc32.c
    src/tool_coordinator.c
    src/madhiporool_coordinator.c
    src/aarivaalan_coordinator.c
    src/sorporool_coordinator.c
)

# ── Library target ────────────────────────────────────────────────────────
if(ARIVULAR_BUILD_SHARED)
    add_library(arivular SHARED ${ARI_SOURCES})
else()
    add_library(arivular STATIC ${ARI_SOURCES})
endif()

if(WIN32)
    set_target_properties(arivular PROPERTIES PREFIX "")
endif()

target_compile_definitions(arivular PRIVATE
    ARIVULAR_BUILD_DLL
    $<$<BOOL:${ARIVULAR_WITH_SORPAYIR}>:ARIVULAR_WITH_SORPAYIR>
    $<$<BOOL:${ARIVULAR_WITH_THARAVU}>:ARIVULAR_WITH_THARAVU>
    $<$<BOOL:${ARIVULAR_WITH_SORKUVAI}>:ARIVULAR_WITH_SORKUVAI>
    $<$<BOOL:${ARIVULAR_WITH_POROOL}>:ARIVULAR_WITH_POROOL>
    $<$<BOOL:${ARIVULAR_WITH_KANIPPU}>:ARIVULAR_WITH_KANIPPU>
    $<$<BOOL:${ARIVULAR_WITH_MADHIPOROOL}>:ARIVULAR_WITH_MADHIPOROOL>
    $<$<BOOL:${ARIVULAR_WITH_AARIVAALAN}>:ARIVULAR_WITH_AARIVAALAN>
    $<$<BOOL:${ARIVULAR_WITH_SORPOROOL}>:ARIVULAR_WITH_SORPOROOL>
)

target_include_directories(arivular
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

if(NOT WIN32)
    target_link_libraries(arivular PRIVATE m)
endif()

if(ARIVULAR_WITH_SORPAYIR)
    target_link_libraries(arivular PRIVATE sorpayir)
endif()
if(ARIVULAR_WITH_THARAVU)
    target_link_libraries(arivular PRIVATE tharavu)
endif()
if(ARIVULAR_WITH_SORKUVAI)
    target_link_libraries(arivular PRIVATE sorkuvai)
endif()
if(ARIVULAR_WITH_POROOL)
    target_link_libraries(arivular PRIVATE porool)
endif()
if(ARIVULAR_WITH_KANIPPU)
    target_link_libraries(arivular PRIVATE kannippu)
endif()
if(ARIVULAR_WITH_MADHIPOROOL)
    target_link_libraries(arivular PRIVATE madhiporool)
endif()
if(ARIVULAR_WITH_AARIVAALAN)
    target_link_libraries(arivular PRIVATE aarivaalan)
endif()
if(ARIVULAR_WITH_SORPOROOL)
    target_link_libraries(arivular PRIVATE sorporool)
endif()

if(NOT WIN32)
    target_link_libraries(arivular PRIVATE ${CMAKE_DL_LIBS})
endif()

# ── Compiler warnings ─────────────────────────────────────────────────────
if(MSVC)
    target_compile_options(arivular PRIVATE /W4 /wd4100 /D_CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(arivular PRIVATE
        -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
    )
endif()

# ── Windows: copy all subsystem DLLs and EXEs into the build directory ───
# Unconditional — these must be present at runtime regardless of link opts.
if(WIN32)
    set(_RUNTIME_FILES
        "${SORPAYIR_DIR}/build/sorpayir.dll"
        "${SORPAYIR_DIR}/build/sorpayir.exe"
        "${THARAVU_DIR}/build/tharavu.dll"
        "${SORKUVAI_DIR}/build/sorkuvai.dll"
        "${POROOL_DIR}/build/porool.dll"
        "${POROOL_DIR}/build/porool.exe"
        "${KANNIPPU_DIR}/build/kannippu.dll"
        "${MADHIPOROOL_DIR}/build/madhiporool.dll"
        "${AARIVAALAN_DIR}/build/Release/aarivaalan.dll"
        "${AARIVAALAN_DIR}/build/libaarivaalan.dll"
        "${SORPOROOL_DIR}/build/sorporool.dll"
    )
    foreach(_FILE ${_RUNTIME_FILES})
        if(EXISTS "${_FILE}")
            add_custom_command(TARGET arivular POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${_FILE}" $<TARGET_FILE_DIR:arivular>
            )
        endif()
    endforeach()
endif()

# ── Deploy config files and data directory alongside built targets ────────
add_custom_command(TARGET arivular POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config/porool.ini"
        $<TARGET_FILE_DIR:arivular>/porool.ini
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config/tharavu.ini"
        $<TARGET_FILE_DIR:arivular>/tharavu.ini
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/knowledge"
        $<TARGET_FILE_DIR:arivular>/knowledge
)

# ── Demo executables (docs/sample/) ──────────────────────────────────────
if(ARIVULAR_BUILD_DEMO)
    add_executable(arivular_demo test/sample/demo.c)
    target_link_libraries(arivular_demo PRIVATE arivular)
    target_include_directories(arivular_demo PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
    )
    if(NOT WIN32)
        target_link_libraries(arivular_demo PRIVATE m)
    endif()

    add_executable(ari_cli test/sample/ari_cli.c)
    target_link_libraries(ari_cli PRIVATE arivular)
    target_include_directories(ari_cli PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
    )
    if(NOT WIN32)
        target_link_libraries(ari_cli PRIVATE m)
    endif()
    set_target_properties(ari_cli PROPERTIES OUTPUT_NAME arivular)
endif()

# ── intent_keywords_init — bootstrap tool for the reasoning keyword ODAT ──
if(ARIVULAR_WITH_THARAVU)
    add_executable(intent_keywords_init src/intent_keywords_init.c)
    target_include_directories(intent_keywords_init PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
        "${THARAVU_DIR}/src/include"
    )
    target_link_libraries(intent_keywords_init PRIVATE tharavu)
    if(NOT WIN32)
        target_link_libraries(intent_keywords_init PRIVATE m)
    endif()
    set_target_properties(intent_keywords_init PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
endif()

# ── Tests — dynamic discovery from test/*.c ───────────────────────────────
if(ARIVULAR_BUILD_TESTS)
    enable_testing()

    file(GLOB ARI_TEST_SRCS "test/*.c")
    foreach(TEST_SRC ${ARI_TEST_SRCS})
        get_filename_component(TEST_NAME ${TEST_SRC} NAME_WE)

        # Skip Windows-specific tests on non-Windows hosts
        if(NOT WIN32 AND TEST_NAME MATCHES ".*_win32$")
            continue()
        endif()

        add_executable(${TEST_NAME} ${TEST_SRC})
        target_link_libraries(${TEST_NAME} PRIVATE arivular)
        target_include_directories(${TEST_NAME} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
        )
        if(NOT WIN32)
            target_link_libraries(${TEST_NAME} PRIVATE m)
        endif()
        add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
        set_tests_properties(${TEST_NAME} PROPERTIES TIMEOUT 30)
    endforeach()
endif()

# ── Install rules ─────────────────────────────────────────────────────────
install(TARGETS arivular
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)
install(FILES src/include/arivular.h DESTINATION include)

# ── Configuration summary ─────────────────────────────────────────────────
message(STATUS "")
message(STATUS "Arivular ${PROJECT_VERSION} configuration:")
message(STATUS "  Library type        : shared=${ARIVULAR_BUILD_SHARED}")
message(STATUS "  SORPAYIR (vocab mgr): ${ARIVULAR_WITH_SORPAYIR}")
message(STATUS "  THARAVU  (data)     : ${ARIVULAR_WITH_THARAVU}")
message(STATUS "  Sorkuvai (vocab)    : ${ARIVULAR_WITH_SORKUVAI}")
message(STATUS "  Porool   (context)  : ${ARIVULAR_WITH_POROOL}")
message(STATUS "  KANNIPPU (sequence) : ${ARIVULAR_WITH_KANIPPU}")
message(STATUS "  MADHIPOROOL (valid) : ${ARIVULAR_WITH_MADHIPOROOL}")
message(STATUS "  AARIVAALAN  (enrich): ${ARIVULAR_WITH_AARIVAALAN}")
message(STATUS "  SORPOROOL   (docparse): ${ARIVULAR_WITH_SORPOROOL}")
message(STATUS "  Tests               : ${ARIVULAR_BUILD_TESTS}")
message(STATUS "  Demo                : ${ARIVULAR_BUILD_DEMO}")
message(STATUS "")
message(STATUS "To enable full functionality:")
message(STATUS "  cmake -B build -DARIVULAR_WITH_SORPAYIR=ON -DARIVULAR_WITH_THARAVU=ON \\")
message(STATUS "        -DARIVULAR_WITH_SORKUVAI=ON -DARIVULAR_WITH_POROOL=ON")
message(STATUS "")
