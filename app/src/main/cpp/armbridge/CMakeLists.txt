cmake_minimum_required(VERSION 3.22)
project(armbridge LANGUAGES CXX)

set(ARMBRIDGE_SOURCES
    armbridge.cpp
    elf_abi.cpp
)

set(ARMBRIDGE_LIBS
    log
)

if(CMAKE_ANDROID_ARCH_ABI STREQUAL "arm64-v8a")
    list(APPEND ARMBRIDGE_SOURCES bridge_host.cpp)
    list(APPEND ARMBRIDGE_LIBS android)
elseif(CMAKE_ANDROID_ARCH_ABI STREQUAL "armeabi-v7a")
    list(APPEND ARMBRIDGE_SOURCES bridge_client.cpp)
endif()

add_library(armbridge SHARED ${ARMBRIDGE_SOURCES})
target_include_directories(armbridge PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(armbridge PRIVATE cxx_std_17)
target_link_libraries(armbridge PRIVATE ${ARMBRIDGE_LIBS})
target_link_options(armbridge PRIVATE -Wl,-z,max-page-size=16384)
