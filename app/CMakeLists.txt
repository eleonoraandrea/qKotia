cmake_minimum_required(VERSION 3.22)
project(QKotiaAndroid VERSION 2.0.29 LANGUAGES CXX)

find_package(Qt6 6.10 REQUIRED COMPONENTS Widgets Network)
qt_standard_project_setup()
qt_policy(SET QTP0002 NEW)
include(FetchContent)
FetchContent_Declare(qrcodegen
    URL https://codeload.github.com/nayuki/QR-Code-generator/tar.gz/refs/tags/v1.8.0
    URL_HASH SHA256=2ec0a4d33d6f521c942eeaf473d42d5fe139abcfa57d2beffe10c5cf7d34ae60
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(qrcodegen)

qt_add_executable(qkotia main.cpp noderpc.cpp noderpc.h "${qrcodegen_SOURCE_DIR}/cpp/qrcodegen.cpp")
target_include_directories(qkotia PRIVATE "${qrcodegen_SOURCE_DIR}/cpp")
target_compile_features(qkotia PRIVATE cxx_std_17)
target_compile_options(qkotia PRIVATE -Wall -Wextra)
target_link_libraries(qkotia PRIVATE Qt6::Widgets Qt6::Network)

if(QKOTIA_REGTEST)
    target_compile_definitions(qkotia PRIVATE QKOTIA_REGTEST)
    set(app_id "cash.kotia.standalone.regtest")
    set(app_name "qKotia Regtest")
else()
    set(app_id "cash.kotia.standalone")
    set(app_name "qKotia")
endif()

if(ANDROID)
    set(node "${CMAKE_CURRENT_SOURCE_DIR}/../native/${ANDROID_ABI}/libkotia_node.so")
    if(NOT EXISTS "${node}")
        message(FATAL_ERROR "Build the Android node for ${ANDROID_ABI} using build-core.sh first")
    endif()
    set_target_properties(qkotia PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
        QT_ANDROID_PACKAGE_NAME "${app_id}"
        QT_ANDROID_APP_NAME "${app_name}"
        QT_ANDROID_APP_ICON "@mipmap/ic_launcher"
        QT_ANDROID_VERSION_NAME "2.0.29"
        QT_ANDROID_VERSION_CODE 20029
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_TARGET_SDK_VERSION 35
    )
endif()
