cmake_minimum_required(VERSION 3.20)

project(ChoppahCore
    VERSION 0.2.0
    DESCRIPTION "Portable CHOPPAH C99 break engine SDK"
    LANGUAGES C CXX
)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

add_library(choppah_core STATIC
    src/engine/adpcm.c
    src/engine/brk.c
    src/engine/brk_fx.c
    src/engine/brk_math.c
    src/engine/brk_split.c
)
add_library(choppah::core ALIAS choppah_core)
set_target_properties(choppah_core PROPERTIES EXPORT_NAME core)
target_compile_features(choppah_core PUBLIC c_std_99)
target_include_directories(choppah_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
if(NOT MSVC)
    target_link_libraries(choppah_core PUBLIC m)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(choppah_core PRIVATE -Wall -Wextra -Werror -Wno-unused-parameter)
endif()

install(TARGETS choppah_core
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

    add_executable(choppah_sdk_cpp_smoke tests/cpp_smoke.cpp)
    target_compile_features(choppah_sdk_cpp_smoke PRIVATE cxx_std_20)
    target_link_libraries(choppah_sdk_cpp_smoke PRIVATE choppah::core)
    add_test(NAME choppah_sdk_cpp_smoke COMMAND choppah_sdk_cpp_smoke)

    add_test(NAME choppah_sdk_installed_consumer
        COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}
            -DTEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/installed-consumer
            -DCONFIG=$<CONFIG>
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/installed-consumer.cmake
    )
endif()
