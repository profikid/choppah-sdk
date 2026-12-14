cmake_minimum_required(VERSION 3.20)

project(ChoppahCore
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

# The convenience core links playback and FX; each now exposes caller-owned context state.
add_library(choppah_core STATIC
    src/engine/brk.c
    src/engine/brk_defaults.c
    src/engine/brk_fx.c
)
add_library(choppah::core ALIAS choppah_core)
set_target_properties(choppah_core PROPERTIES EXPORT_NAME core)
choppah_configure_library(choppah_core)
target_link_libraries(choppah_core PUBLIC choppah::adpcm choppah::sample_tools)
if(NOT MSVC)
    target_link_libraries(choppah_core PUBLIC m)
endif()

install(TARGETS choppah_math choppah_adpcm choppah_sample_tools choppah_core
    EXPORT ChoppahCoreTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
install(DIRECTORY include/choppah/engine
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/choppah
)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/ChoppahCore)
install(EXPORT ChoppahCoreTargets
    FILE ChoppahCoreTargets.cmake
    NAMESPACE choppah::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ChoppahCore
)
configure_package_config_file(
    cmake/ChoppahCoreConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/ChoppahCoreConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ChoppahCore
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/ChoppahCoreConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/ChoppahCoreConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/ChoppahCoreConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ChoppahCore
)

include(CTest)
if(BUILD_TESTING)
    add_executable(choppah_sdk_c_smoke tests/c_smoke.c)
    target_link_libraries(choppah_sdk_c_smoke PRIVATE choppah::core)
    add_test(NAME choppah_sdk_c_smoke COMMAND choppah_sdk_c_smoke)

    # Full deterministic engine regression suite, carried over from the core's
    # host acceptance harness. WAVs are written only into the build tree.
    add_executable(choppah_sdk_engine_regression
        tests/engine/test_engine.c
        tests/engine/brk_synth.c
    )
    target_include_directories(choppah_sdk_engine_regression PRIVATE tests/engine)
    target_link_libraries(choppah_sdk_engine_regression PRIVATE choppah::core choppah::sample_tools)
    add_test(NAME choppah_sdk_engine_regression
        COMMAND choppah_sdk_engine_regression ${CMAKE_CURRENT_BINARY_DIR}/engine-regression
    )
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/engine-regression)

    add_executable(choppah_sdk_contexts
        tests/engine/test_contexts.c
        tests/engine/brk_synth.c
    )
    target_include_directories(choppah_sdk_contexts PRIVATE tests/engine)
    target_link_libraries(choppah_sdk_contexts PRIVATE choppah::core)
    add_test(NAME choppah_sdk_contexts COMMAND choppah_sdk_contexts)

    add_executable(choppah_sdk_cpp_smoke tests/cpp_smoke.cpp)
    target_compile_features(choppah_sdk_cpp_smoke PRIVATE cxx_std_20)
    target_link_libraries(choppah_sdk_cpp_smoke PRIVATE choppah::core)
    add_test(NAME choppah_sdk_cpp_smoke COMMAND choppah_sdk_cpp_smoke)

    add_executable(choppah_sdk_adpcm_component tests/components/adpcm.c)
    target_link_libraries(choppah_sdk_adpcm_component PRIVATE choppah::adpcm)
    add_test(NAME choppah_sdk_adpcm_component COMMAND choppah_sdk_adpcm_component)

    add_executable(choppah_sdk_math_component tests/components/math.c)
    target_link_libraries(choppah_sdk_math_component PRIVATE choppah::math)
    add_test(NAME choppah_sdk_math_component COMMAND choppah_sdk_math_component)

    add_executable(choppah_sdk_sample_tools_component tests/components/sample_tools.c)
    target_link_libraries(choppah_sdk_sample_tools_component PRIVATE choppah::sample_tools)
    add_test(NAME choppah_sdk_sample_tools_component COMMAND choppah_sdk_sample_tools_component)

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
