cmake_minimum_required(VERSION 3.20)

project(ChoppahSDK
    VERSION 0.3.0
    DESCRIPTION "Portable CHOPPAH C99 break engine SDK"
    LANGUAGES C CXX
)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

function(choppah_configure_library target)
    target_compile_features(${target} PUBLIC c_std_99)
    target_include_directories(${target}
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    )
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -Wno-unused-parameter)
    endif()
endfunction()

# Stateless utilities are real, independently linkable package components.
add_library(choppah_math STATIC src/engine/brk_math.c)
add_library(choppah::math ALIAS choppah_math)
set_target_properties(choppah_math PROPERTIES EXPORT_NAME math)
choppah_configure_library(choppah_math)

add_library(choppah_adpcm STATIC src/engine/adpcm.c)
add_library(choppah::adpcm ALIAS choppah_adpcm)
set_target_properties(choppah_adpcm PROPERTIES EXPORT_NAME adpcm)
choppah_configure_library(choppah_adpcm)

add_library(choppah_sample_tools STATIC src/engine/brk_split.c)
add_library(choppah::sample_tools ALIAS choppah_sample_tools)
set_target_properties(choppah_sample_tools PROPERTIES EXPORT_NAME sample_tools)
choppah_configure_library(choppah_sample_tools)
target_link_libraries(choppah_sample_tools PUBLIC choppah::math)

# Optional mono bass synthesis. It is separate from the frozen break playback/FX context API.
add_library(choppah_synth STATIC src/synth/bass.c)
add_library(choppah::synth ALIAS choppah_synth)
set_target_properties(choppah_synth PROPERTIES EXPORT_NAME synth)
choppah_configure_library(choppah_synth)
if(NOT MSVC)
    target_link_libraries(choppah_synth PUBLIC m)
endif()

# Akai-style cyclic stretching of a whole sample (the engine has it live: brk_cyclic_ctx).
add_library(choppah_akai_stretch STATIC src/engine/akai_stretch.c)
add_library(choppah::akai_stretch ALIAS choppah_akai_stretch)
set_target_properties(choppah_akai_stretch PROPERTIES EXPORT_NAME akai_stretch)
choppah_configure_library(choppah_akai_stretch)

# CHOPPAH's packs read: bytes in, checked views out. It stands beside the engine and links only the ADPCM decoder.
add_library(choppah_pack STATIC src/pack/pack.c src/pack/pack_meta.c)
add_library(choppah::pack ALIAS choppah_pack)
set_target_properties(choppah_pack PROPERTIES EXPORT_NAME pack)
choppah_configure_library(choppah_pack)
target_link_libraries(choppah_pack PUBLIC choppah::adpcm)
if(NOT MSVC)
    target_link_libraries(choppah_pack PUBLIC m)
endif()

# One supported engine target: explicit caller-owned playback and FX contexts only.
add_library(choppah_engine STATIC
    src/engine/brk.c
    src/engine/brk_render.c
    src/engine/brk_pad.c
    src/engine/brk_modifier.c
    src/engine/brk_voice.c
    src/engine/brk_scheduler.c
    src/engine/brk_scratch.c
    src/engine/brk_generator.c
    src/engine/brk_context.c
    src/engine/brk_handoff.c
    src/engine/brk_voice_render.c
    src/engine/brk_layer_render.c
    src/engine/brk_layer_api.c
    src/engine/brk_defaults.c
    src/engine/brk_fx.c
    src/engine/brk_fx_chain.c
    src/engine/brk_fx_context.c
    src/engine/brk_fx_render.c
    src/engine/brk_fx_slot_config.c
    src/engine/brk_fx_modulation.c
    src/engine/brk_fx_delay.c
    src/engine/brk_fx_reverb.c
    src/engine/brk_fx_presets.c
    src/engine/brk_fx_filter.c
    src/engine/brk_fx_defaults.c
)
add_library(choppah::engine ALIAS choppah_engine)
set_target_properties(choppah_engine PROPERTIES EXPORT_NAME engine)
choppah_configure_library(choppah_engine)
target_link_libraries(choppah_engine PUBLIC choppah::adpcm choppah::sample_tools)
if(NOT MSVC)
    target_link_libraries(choppah_engine PUBLIC m)
endif()

install(TARGETS choppah_math choppah_adpcm choppah_sample_tools choppah_pack choppah_engine choppah_synth choppah_akai_stretch
    EXPORT ChoppahSDKTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY include/choppah/engine include/choppah/pack include/choppah/synth
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/choppah
)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/ChoppahSDK)
install(EXPORT ChoppahSDKTargets
    FILE ChoppahSDKTargets.cmake
    NAMESPACE choppah::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ChoppahSDK
)
configure_package_config_file(
    cmake/ChoppahSDKConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/ChoppahSDKConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ChoppahSDK
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/ChoppahSDKConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/ChoppahSDKConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/ChoppahSDKConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ChoppahSDK
)

include(CTest)
if(BUILD_TESTING)
    add_executable(choppah_sdk_context_smoke tests/context_only_smoke.c)
    target_link_libraries(choppah_sdk_context_smoke PRIVATE choppah::engine)
    add_test(NAME choppah_sdk_context_smoke COMMAND choppah_sdk_context_smoke)

    # Public, runnable example: compile and execute the paired-context integration shown in docs.
    add_executable(choppah_sdk_context_example examples/context_smoke.c)
    target_link_libraries(choppah_sdk_context_example PRIVATE choppah::engine)
    add_test(NAME choppah_sdk_context_example COMMAND choppah_sdk_context_example)

    add_executable(choppah_sdk_c_smoke tests/c_smoke.c)
    target_link_libraries(choppah_sdk_c_smoke PRIVATE choppah::engine)
    add_test(NAME choppah_sdk_c_smoke COMMAND choppah_sdk_c_smoke)

    # Explicit ABI size probe. CI archives this host report; target consumers must run
    # the same probe with their real compiler/ABI before treating it as device memory.
    add_executable(choppah_sdk_memory_report tools/memory_report.c)
    target_link_libraries(choppah_sdk_memory_report PRIVATE choppah::engine)

    # Full deterministic engine regression suite, carried over from the original host acceptance harness.
    # WAVs are written only into the build tree.
    add_executable(choppah_sdk_engine_regression
        tests/engine/test_engine.c
        tests/engine/brk_synth.c
    )
    target_include_directories(choppah_sdk_engine_regression PRIVATE tests/engine)
    target_link_libraries(choppah_sdk_engine_regression PRIVATE choppah::engine choppah::sample_tools)
    add_test(NAME choppah_sdk_engine_regression
        COMMAND choppah_sdk_engine_regression ${CMAKE_CURRENT_BINARY_DIR}/engine-regression
    )
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/engine-regression)

    add_executable(choppah_sdk_contexts
        tests/engine/test_contexts.c
        tests/engine/brk_synth.c
    )
    target_include_directories(choppah_sdk_contexts PRIVATE tests/engine)
    target_link_libraries(choppah_sdk_contexts PRIVATE choppah::engine)
    add_test(NAME choppah_sdk_contexts COMMAND choppah_sdk_contexts)

    add_executable(choppah_sdk_cpp_smoke tests/cpp_smoke.cpp)
    target_compile_features(choppah_sdk_cpp_smoke PRIVATE cxx_std_20)
    target_link_libraries(choppah_sdk_cpp_smoke PRIVATE choppah::engine)
    add_test(NAME choppah_sdk_cpp_smoke COMMAND choppah_sdk_cpp_smoke)

    add_executable(choppah_sdk_synth_component tests/components/synth.c)
    target_link_libraries(choppah_sdk_synth_component PRIVATE choppah::synth)
    add_test(NAME choppah_sdk_synth_component COMMAND choppah_sdk_synth_component)

    add_executable(choppah_sdk_adpcm_component tests/components/adpcm.c)
    target_link_libraries(choppah_sdk_adpcm_component PRIVATE choppah::adpcm)
    add_test(NAME choppah_sdk_adpcm_component COMMAND choppah_sdk_adpcm_component)

    add_executable(choppah_sdk_math_component tests/components/math.c)
    target_link_libraries(choppah_sdk_math_component PRIVATE choppah::math)
    add_test(NAME choppah_sdk_math_component COMMAND choppah_sdk_math_component)

    add_executable(choppah_sdk_pack_component tests/components/pack.c)
    target_link_libraries(choppah_sdk_pack_component PRIVATE choppah::pack)
    add_test(NAME choppah_sdk_pack_component COMMAND choppah_sdk_pack_component)

    add_executable(choppah_sdk_sample_tools_component tests/components/sample_tools.c)
    target_link_libraries(choppah_sdk_sample_tools_component PRIVATE choppah::sample_tools)
    add_test(NAME choppah_sdk_sample_tools_component COMMAND choppah_sdk_sample_tools_component)

    add_executable(choppah_sdk_akai_stretch_component tests/components/akai_stretch.c)
    target_link_libraries(choppah_sdk_akai_stretch_component PRIVATE choppah::akai_stretch)
    if(NOT MSVC)
        target_link_libraries(choppah_sdk_akai_stretch_component PRIVATE m)
    endif()
    add_test(NAME choppah_sdk_akai_stretch_component COMMAND choppah_sdk_akai_stretch_component)

    # The test packs (tools/make_test_packs.mjs): what the reader finds, against what the hub's own module finds.
    file(GLOB CHOPPAH_TEST_PACKS CONFIGURE_DEPENDS tests/packs/*/*.chpk tests/packs/*/*.chim tests/packs/*/*.chb)
    set(CHOPPAH_GOOD_PACKS ${CHOPPAH_TEST_PACKS})
    list(FILTER CHOPPAH_GOOD_PACKS EXCLUDE REGEX "/refused/")
    add_executable(choppah_sdk_packs tests/packs/test_packs.c tests/packs/dump.c)
    target_link_libraries(choppah_sdk_packs PRIVATE choppah::pack)
    add_test(NAME choppah_sdk_packs COMMAND choppah_sdk_packs ${CHOPPAH_TEST_PACKS})
    add_executable(choppah_sdk_packs_use tests/packs/test_use.c)
    target_link_libraries(choppah_sdk_packs_use PRIVATE choppah::pack choppah::engine)
    add_test(NAME choppah_sdk_packs_use COMMAND choppah_sdk_packs_use 2000 ${CHOPPAH_GOOD_PACKS})

    add_test(NAME choppah_sdk_installed_consumer
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}
            -DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/installed-consumer
            -DCONFIG=$<CONFIG>
            "-DCMAKE_C_FLAGS=${CMAKE_C_FLAGS}"
            "-DCMAKE_CXX_FLAGS=${CMAKE_CXX_FLAGS}"
            "-DCMAKE_EXE_LINKER_FLAGS=${CMAKE_EXE_LINKER_FLAGS}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/installed-consumer.cmake
    )
endif()
