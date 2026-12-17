cmake_minimum_required(VERSION 3.20)
project(choppah_sdk_external_consumer LANGUAGES C)
find_package(ChoppahSDK CONFIG REQUIRED)

add_executable(choppah_external_consumer main.c)
target_link_libraries(choppah_external_consumer PRIVATE choppah::engine)

add_executable(choppah_external_adpcm ../components/adpcm.c)
target_link_libraries(choppah_external_adpcm PRIVATE choppah::adpcm)

add_executable(choppah_external_math ../components/math.c)
target_link_libraries(choppah_external_math PRIVATE choppah::math)

add_executable(choppah_external_sample_tools ../components/sample_tools.c)
target_link_libraries(choppah_external_sample_tools PRIVATE choppah::sample_tools)

add_executable(choppah_external_pack ../components/pack.c)
target_link_libraries(choppah_external_pack PRIVATE choppah::pack)

add_executable(choppah_external_synth synth.c)
target_link_libraries(choppah_external_synth PRIVATE choppah::synth)
