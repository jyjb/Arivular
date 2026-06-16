cmake_minimum_required(VERSION 3.16)
project(Arivular VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ── Route all compiled outputs into build/ ─────────────────────────────────
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# MinGW ld BFD assertion workaround: cmake's default shared library link rule
# uses --whole-archive on the intermediate objects.a, which triggers ld exit 5
# on this toolchain. Override to link objects directly without --whole-archive.
if(WIN32 AND NOT MSVC)
    set(CMAKE_C_CREATE_SHARED_LIBRARY
        "<CMAKE_C_COMPILER> <LANGUAGE_COMPILE_FLAGS> <CMAKE_SHARED_LIBRARY_CREATE_C_FLAGS> <LINK_FLAGS> -o <TARGET> -Wl,--out-implib,<TARGET_IMPLIB> -Wl,--major-image-version,0,--minor-image-version,0 <OBJECTS> <LINK_LIBRARIES>"
    )
endif()

# ── Build options ─────────────────────────────────────────────────────────
option(ARIVULAR_WITH_SORPAYIR "Link against SORPAYIR.dll vocabulary manager" OFF)
option(ARIVULAR_WITH_THARAVU  "Link against THARAVU.dll data layer"          OFF)
option(ARIVULAR_WITH_SORKUVAI "Link against Sorkuvai.dll vocabulary engine"  OFF)
option(ARIVULAR_WITH_POROOL   "Link against Porool.dll context retrieval"    OFF)
option(ARIVULAR_WITH_KANIPPU      "Link against KANNIPPU.dll sequence encoder"    OFF)
option(ARIVULAR_WITH_MADHIPOROOL  "Link against MADHIPOROOL.dll validation cortex" OFF)
option(ARIVULAR_WITH_AARIVAALAN  "Link against AARIVAALAN.dll semantic enrichment" OFF)
option(ARIVULAR_WITH_SORPOROOL     "Link against SORPOROOL.dll document cognition"   OFF)
option(ARIVULAR_WITH_ARIVUPOROOL   "Enable ARIVUPOROOL domain knowledge enrichment"  OFF)
option(ARIVULAR_WITH_SLM           "Link against SLispManager.dll for .ocfg loading" OFF)
option(ARIVULAR_BUILD_TESTS        "Build the test executables"                      ON)
option(ARIVULAR_BUILD_DEMO    "Build the demo executables"                   OFF)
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
        set(_SP_IMPLIB "${SORPAYIR_DIR}/build/libsorpayir.dll.a")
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
        set(_PR_IMPLIB "${POROOL_DIR}/build/libporool.dll.a")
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
            set(_AV_DLL    "${AARIVAALAN_DIR}/build/aarivaalan.dll")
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

# ── Imported target: ARIVUPOROOL ─────────────────────────────────────────
if(ARIVULAR_WITH_ARIVUPOROOL)
    set(ARIVUPOROOL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../ARIVUPOROOL" CACHE PATH "ARIVUPOROOL repo root")
    if(WIN32)
        set(_AVP_IMPLIB "${ARIVUPOROOL_DIR}/build/libarivuporool.dll.a")
        set(_AVP_DLL    "${ARIVUPOROOL_DIR}/build/arivuporool.dll")
    else()
        set(_AVP_IMPLIB "${ARIVUPOROOL_DIR}/build/libarivuporool.so")
        set(_AVP_DLL    "${ARIVUPOROOL_DIR}/build/libarivuporool.so")
    endif()

    if(NOT EXISTS "${_AVP_IMPLIB}")
        message(WARNING "ARIVUPOROOL library not found at ${_AVP_IMPLIB}. Disabling ARIVULAR_WITH_ARIVUPOROOL.")
        set(ARIVULAR_WITH_ARIVUPOROOL OFF)
    else()
        add_library(arivuporool_imp SHARED IMPORTED)
        set_target_properties(arivuporool_imp PROPERTIES
            IMPORTED_IMPLIB               "${_AVP_IMPLIB}"
            IMPORTED_LOCATION             "${_AVP_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${ARIVUPOROOL_DIR}/src/include"
        )
        message(STATUS "ARIVUPOROOL found: ${_AVP_IMPLIB}")
    endif()
endif()

# ── Imported target: SLispManager ────────────────────────────────────────
if(ARIVULAR_WITH_SLM)
    if(WIN32)
        set(_SLM_IMPLIB "${SLM_DIR}/build/libslispmanager.dll.a")
        set(_SLM_DLL    "${SLM_DIR}/build/slispmanager.dll")
    else()
        set(_SLM_IMPLIB "${SLM_DIR}/build/libslispmanager.so")
        set(_SLM_DLL    "${SLM_DIR}/build/libslispmanager.so")
    endif()

    if(NOT EXISTS "${_SLM_IMPLIB}")
        message(WARNING "SLispManager library not found at ${_SLM_IMPLIB}. Disabling ARIVULAR_WITH_SLM.")
        set(ARIVULAR_WITH_SLM OFF)
    else()
        add_library(slispmanager SHARED IMPORTED)
        set_target_properties(slispmanager PROPERTIES
            IMPORTED_IMPLIB               "${_SLM_IMPLIB}"
            IMPORTED_LOCATION             "${_SLM_DLL}"
            INTERFACE_INCLUDE_DIRECTORIES "${SLM_DIR}/src/include"
        )
        message(STATUS "SLispManager found: ${_SLM_IMPLIB}")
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
    src/tool_registry.c
    src/memory_manager.c
    src/scheduler.c
    src/logger.c
    src/ari_contract.c
    src/ari_crc32.c
    src/tool_coordinator.c
    src/madhiporool_coordinator.c
    src/aarivaalan_coordinator.c
    src/sorporool_coordinator.c
    src/arivuporool_coordinator.c
)

# ── Library target ────────────────────────────────────────────────────────
# Use an OBJECT library to avoid cmake bundling .obj files into an intermediate
# objects.a archive. Direct linking of .obj files avoids a MinGW ld BFD
# assertion triggered by --whole-archive on this toolchain.
add_library(arivular_objs OBJECT ${ARI_SOURCES})

if(ARIVULAR_BUILD_SHARED)
    add_library(arivular SHARED $<TARGET_OBJECTS:arivular_objs>)
else()
    add_library(arivular STATIC $<TARGET_OBJECTS:arivular_objs>)
endif()

if(WIN32)
    set_target_properties(arivular PROPERTIES PREFIX "")
    if(NOT MSVC)
        # -Wl,-w suppresses the ld 2.45 BFD assertion (exit 5) that occurs when
        # linking many objects with __declspec(dllexport) .drectve sections.
        # The assertion is non-fatal but collect2 treats it as an error; -w
        # prevents the assertion from triggering.
        target_link_options(arivular PRIVATE -Wl,-w)
    endif()
endif()

# Compile definitions and private includes apply to the OBJECT library
# (where compilation actually happens).
set(_ARI_DEFS
    ARIVULAR_BUILD_DLL
    $<$<BOOL:${ARIVULAR_WITH_SORPAYIR}>:ARIVULAR_WITH_SORPAYIR>
    $<$<BOOL:${ARIVULAR_WITH_THARAVU}>:ARIVULAR_WITH_THARAVU>
    $<$<BOOL:${ARIVULAR_WITH_SORKUVAI}>:ARIVULAR_WITH_SORKUVAI>
    $<$<BOOL:${ARIVULAR_WITH_POROOL}>:ARIVULAR_WITH_POROOL>
    $<$<BOOL:${ARIVULAR_WITH_KANIPPU}>:ARIVULAR_WITH_KANIPPU>
    $<$<BOOL:${ARIVULAR_WITH_MADHIPOROOL}>:ARIVULAR_WITH_MADHIPOROOL>
    $<$<BOOL:${ARIVULAR_WITH_AARIVAALAN}>:ARIVULAR_WITH_AARIVAALAN>
    $<$<BOOL:${ARIVULAR_WITH_SORPOROOL}>:ARIVULAR_WITH_SORPOROOL>
    $<$<BOOL:${ARIVULAR_WITH_ARIVUPOROOL}>:ARIVULAR_WITH_ARIVUPOROOL>
    $<$<BOOL:${ARIVULAR_WITH_SLM}>:ARIVULAR_WITH_SLM>
)
target_compile_definitions(arivular_objs PRIVATE ${_ARI_DEFS})
target_compile_definitions(arivular     PRIVATE ${_ARI_DEFS})

target_include_directories(arivular_objs
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_include_directories(arivular
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

if(NOT WIN32)
    target_link_libraries(arivular PRIVATE m)
endif()

# Link subsystem libraries to both targets: arivular_objs inherits
# INTERFACE_INCLUDE_DIRECTORIES (no actual linking for OBJECT libs);
# arivular inherits them for the final link step.
if(ARIVULAR_WITH_SORPAYIR)
    target_link_libraries(arivular_objs PRIVATE sorpayir)
    target_link_libraries(arivular     PRIVATE sorpayir)
endif()
if(ARIVULAR_WITH_THARAVU)
    target_link_libraries(arivular_objs PRIVATE tharavu)
    target_link_libraries(arivular     PRIVATE tharavu)
endif()
if(ARIVULAR_WITH_SORKUVAI)
    target_link_libraries(arivular_objs PRIVATE sorkuvai)
    target_link_libraries(arivular     PRIVATE sorkuvai)
endif()
if(ARIVULAR_WITH_POROOL)
    target_link_libraries(arivular_objs PRIVATE porool)
    target_link_libraries(arivular     PRIVATE porool)
endif()
if(ARIVULAR_WITH_KANIPPU)
    target_link_libraries(arivular_objs PRIVATE kannippu)
    target_link_libraries(arivular     PRIVATE kannippu)
endif()
if(ARIVULAR_WITH_MADHIPOROOL)
    target_link_libraries(arivular_objs PRIVATE madhiporool)
    target_link_libraries(arivular     PRIVATE madhiporool)
endif()
if(ARIVULAR_WITH_AARIVAALAN)
    target_link_libraries(arivular_objs PRIVATE aarivaalan)
    target_link_libraries(arivular     PRIVATE aarivaalan)
endif()
if(ARIVULAR_WITH_SORPOROOL)
    target_link_libraries(arivular_objs PRIVATE sorporool)
    target_link_libraries(arivular     PRIVATE sorporool)
endif()
if(ARIVULAR_WITH_ARIVUPOROOL)
    target_link_libraries(arivular_objs PRIVATE arivuporool_imp)
    target_link_libraries(arivular     PRIVATE arivuporool_imp)
endif()
if(ARIVULAR_WITH_SLM)
    target_link_libraries(arivular_objs PRIVATE slispmanager)
    target_link_libraries(arivular     PRIVATE slispmanager)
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
    set(SLM_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../sLispManager" CACHE PATH "sLispManager repo root")
    set(_RUNTIME_FILES
        "${SORPAYIR_DIR}/build/sorpayir.dll"
        "${THARAVU_DIR}/build/tharavu.dll"
        "${SORKUVAI_DIR}/build/sorkuvai.dll"
        "${POROOL_DIR}/build/porool.dll"
        "${KANNIPPU_DIR}/build/kannippu.dll"
        "${MADHIPOROOL_DIR}/build/madhiporool.dll"
        "${AARIVAALAN_DIR}/build/Release/aarivaalan.dll"
        "${AARIVAALAN_DIR}/build/aarivaalan.dll"
        "${SORPOROOL_DIR}/build/sorporool.dll"
        "${SLM_DIR}/build/slispmanager.dll"
        "${CMAKE_CURRENT_SOURCE_DIR}/../ARIVUPOROOL/build/arivuporool.dll"
    )
    # zlib1.dll — porool.dll imports it, but it ships with the MinGW/UCRT
    # toolchain, not the Porool build.  Locate it next to the C compiler (or in
    # Porool's build dir if vendored there) so a clean build is self-contained.
    get_filename_component(_TOOLCHAIN_BIN "${CMAKE_C_COMPILER}" DIRECTORY)
    find_file(ZLIB1_DLL
        NAMES zlib1.dll
        PATHS "${POROOL_DIR}/build" "${_TOOLCHAIN_BIN}"
        NO_DEFAULT_PATH
    )
    if(ZLIB1_DLL)
        list(APPEND _RUNTIME_FILES "${ZLIB1_DLL}")
        message(STATUS "zlib1.dll found: ${ZLIB1_DLL}")
    else()
        message(WARNING "zlib1.dll not found near toolchain — porool.dll will "
                        "fail to load at runtime. Set ZLIB1_DLL manually.")
    endif()

    foreach(_FILE ${_RUNTIME_FILES})
        if(EXISTS "${_FILE}")
            add_custom_command(TARGET arivular POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${_FILE}" $<TARGET_FILE_DIR:arivular>
            )
        endif()
    endforeach()

    # tharavu.dll is already in _RUNTIME_FILES above — no alias copy needed.
    #
    # NOTE: sorporool.dll must import "porool.dll" (the canonical DLL name), NOT
    # "libporool.dll".  A stale sorporool.dll linked against an older Porool
    # import lib would import "libporool.dll" and force a duplicate Porool module
    # to load (split-brain global state).  The fix is to rebuild SORPOROOL against
    # the current Porool import lib (which records porool.dll) — do not add a
    # libporool.dll alias here.
endif()

# ── Deploy knowledge directory alongside built targets ────────────────────
# ari_cli reads arivular.ocfg only. porool.ocfg / tharavu.ocfg belong in
# their own repo build dirs — NOT here.
add_custom_command(TARGET arivular POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory
        $<TARGET_FILE_DIR:arivular>/knowledge
)

# ── Main CLI (ari_cli → arivular.exe) — always built ─────────────────────
add_executable(ari_cli test/sample/ari_cli.c)
target_link_libraries(ari_cli PRIVATE arivular)
target_include_directories(ari_cli PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
)
if(ARIVULAR_WITH_THARAVU)
    target_link_libraries(ari_cli PRIVATE tharavu)
    target_include_directories(ari_cli PRIVATE "${THARAVU_DIR}/src/include")
    target_compile_definitions(ari_cli PRIVATE ARIVULAR_WITH_THARAVU)
endif()
if(ARIVULAR_WITH_SLM)
    target_link_libraries(ari_cli PRIVATE slispmanager)
    target_include_directories(ari_cli PRIVATE "${SLM_DIR}/src/include")
    target_compile_definitions(ari_cli PRIVATE ARIVULAR_WITH_SLM)
endif()
if(ARIVULAR_WITH_SORPAYIR)
    target_link_libraries(ari_cli PRIVATE sorpayir)
    target_include_directories(ari_cli PRIVATE "${SORPAYIR_DIR}/src/include")
    target_compile_definitions(ari_cli PRIVATE ARIVULAR_WITH_SORPAYIR)
endif()
if(ARIVULAR_WITH_POROOL)
    target_link_libraries(ari_cli PRIVATE porool)
    target_include_directories(ari_cli PRIVATE "${POROOL_DIR}/src/include")
    target_compile_definitions(ari_cli PRIVATE ARIVULAR_WITH_POROOL)
endif()
if(NOT WIN32)
    target_link_libraries(ari_cli PRIVATE m)
endif()
set_target_properties(ari_cli PROPERTIES OUTPUT_NAME arivular_CLI)

# ── Demo executable (docs/sample/demo.c) ─────────────────────────────────
if(ARIVULAR_BUILD_DEMO)
    add_executable(arivular_demo test/sample/demo.c)
    set_target_properties(arivular_demo PROPERTIES OUTPUT_NAME arivular_demo_CLI)
    target_link_libraries(arivular_demo PRIVATE arivular)
    target_include_directories(arivular_demo PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/include"
    )
    if(NOT WIN32)
        target_link_libraries(arivular_demo PRIVATE m)
    endif()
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
        set_target_properties(${TEST_NAME} PROPERTIES OUTPUT_NAME ${TEST_NAME}_CLI)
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
message(STATUS "  ARIVUPOROOL (domain)  : ${ARIVULAR_WITH_ARIVUPOROOL}")
message(STATUS "  SLispManager (ocfg)   : ${ARIVULAR_WITH_SLM}")
message(STATUS "  Tests               : ${ARIVULAR_BUILD_TESTS}")
message(STATUS "  Demo                : ${ARIVULAR_BUILD_DEMO}")
message(STATUS "")
message(STATUS "To enable full functionality:")
message(STATUS "  cmake -B build -DARIVULAR_WITH_SORPAYIR=ON -DARIVULAR_WITH_THARAVU=ON \\")
message(STATUS "        -DARIVULAR_WITH_SORKUVAI=ON -DARIVULAR_WITH_POROOL=ON")
message(STATUS "")
