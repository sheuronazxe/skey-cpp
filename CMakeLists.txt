cmake_minimum_required(VERSION 3.15)
project(skey LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(ONNXRUNTIME_VERSION "1.19.2")

if(WIN32)
    set(ONNXRUNTIME_DIR "${CMAKE_BINARY_DIR}/onnxruntime-win-x64-${ONNXRUNTIME_VERSION}")
    set(ONNXRUNTIME_URL "https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/onnxruntime-win-x64-${ONNXRUNTIME_VERSION}.zip")
elseif(LINUX)
    set(ONNXRUNTIME_DIR "${CMAKE_BINARY_DIR}/onnxruntime-linux-x64-${ONNXRUNTIME_VERSION}")
    set(ONNXRUNTIME_URL "https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/onnxruntime-linux-x64-${ONNXRUNTIME_VERSION}.tgz")
elseif(APPLE)
    set(ONNXRUNTIME_DIR "${CMAKE_BINARY_DIR}/onnxruntime-osx-universal2-${ONNXRUNTIME_VERSION}")
    set(ONNXRUNTIME_URL "https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/onnxruntime-osx-universal2-${ONNXRUNTIME_VERSION}.tgz")
endif()

if(NOT EXISTS "${ONNXRUNTIME_DIR}/include")
    message(STATUS "Downloading ONNX Runtime...")
    if(WIN32)
        file(DOWNLOAD "${ONNXRUNTIME_URL}" "${CMAKE_BINARY_DIR}/onnxruntime.zip" SHOW_PROGRESS)
        execute_process(COMMAND powershell -Command "Expand-Archive -Path '${CMAKE_BINARY_DIR}/onnxruntime.zip' -DestinationPath '${CMAKE_BINARY_DIR}' -Force")
        file(REMOVE "${CMAKE_BINARY_DIR}/onnxruntime.zip")
        file(GLOB ONNXRUNTIME_EXTRACTED "${CMAKE_BINARY_DIR}/onnxruntime-win-x64-*")
        if(ONNXRUNTIME_EXTRACTED)
            file(RENAME "${ONNXRUNTIME_EXTRACTED}" "${ONNXRUNTIME_DIR}")
        endif()
    else()
        file(DOWNLOAD "${ONNXRUNTIME_URL}" "${CMAKE_BINARY_DIR}/onnxruntime.tar.gz" SHOW_PROGRESS)
        execute_process(COMMAND ${CMAKE_COMMAND} -E tar xzf "${CMAKE_BINARY_DIR}/onnxruntime.tar.gz" WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
        file(REMOVE "${CMAKE_BINARY_DIR}/onnxruntime.tar.gz")
    endif()
    message(STATUS "ONNX Runtime downloaded to ${ONNXRUNTIME_DIR}")
endif()

set(ONNXRUNTIME_ROOT "${ONNXRUNTIME_DIR}" CACHE PATH "ONNX Runtime root")

find_path(ONNXRUNTIME_INCLUDE_DIR NAMES onnxruntime_cxx_api.h PATHS "${ONNXRUNTIME_ROOT}" PATH_SUFFIXES include REQUIRED)
find_library(ONNXRUNTIME_LIBRARY NAMES onnxruntime PATHS "${ONNXRUNTIME_ROOT}" PATH_SUFFIXES lib lib64 REQUIRED)

set(DEPS_DIR "${CMAKE_BINARY_DIR}/deps")
file(MAKE_DIRECTORY "${DEPS_DIR}")

if(NOT EXISTS "${DEPS_DIR}/dr_wav.h")
    file(DOWNLOAD "https://raw.githubusercontent.com/mackron/dr_libs/master/dr_wav.h" "${DEPS_DIR}/dr_wav.h" SHOW_PROGRESS)
    file(DOWNLOAD "https://raw.githubusercontent.com/mackron/dr_libs/master/dr_flac.h" "${DEPS_DIR}/dr_flac.h" SHOW_PROGRESS)
endif()

if(NOT EXISTS "${DEPS_DIR}/minimp3.h")
    file(DOWNLOAD "https://raw.githubusercontent.com/lieff/minimp3/master/minimp3.h" "${DEPS_DIR}/minimp3.h" SHOW_PROGRESS)
    file(DOWNLOAD "https://raw.githubusercontent.com/lieff/minimp3/master/minimp3_ex.h" "${DEPS_DIR}/minimp3_ex.h" SHOW_PROGRESS)
endif()

add_executable(skey ${CMAKE_CURRENT_SOURCE_DIR}/src/skey.cpp)
target_include_directories(skey PRIVATE ${ONNXRUNTIME_INCLUDE_DIR} ${DEPS_DIR})
target_link_libraries(skey PRIVATE ${ONNXRUNTIME_LIBRARY})

# RPATH: buscar libs en lib/ relativo al ejecutable
set_target_properties(skey PROPERTIES
    BUILD_RPATH "$ORIGIN/lib"
    INSTALL_RPATH "$ORIGIN/lib"
)

if(WIN32)
    target_link_libraries(skey PRIVATE ws2_32)
elseif(LINUX)
    target_link_libraries(skey PRIVATE pthread)
endif()

# Copiar librerías (a lib/ en Linux/Mac, al root en Windows)
if(NOT WIN32)
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
endif()

if(WIN32)
    file(GLOB ONNXRUNTIME_DLLS "${ONNXRUNTIME_ROOT}/lib/*.dll")
    if(ONNXRUNTIME_DLLS)
        add_custom_command(TARGET skey POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ONNXRUNTIME_DLLS} "$<TARGET_FILE_DIR:skey>")
    endif()
elseif(LINUX)
    add_custom_command(TARGET skey POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ONNXRUNTIME_ROOT}/lib/libonnxruntime.so.1" "${CMAKE_BINARY_DIR}/lib/")
    add_custom_command(TARGET skey POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ONNXRUNTIME_ROOT}/lib/libonnxruntime.so.1.19.2" "${CMAKE_BINARY_DIR}/lib/")
    add_custom_command(TARGET skey POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ONNXRUNTIME_ROOT}/lib/libonnxruntime_providers_shared.so" "${CMAKE_BINARY_DIR}/lib/")
elseif(APPLE)
    file(GLOB ONNXRUNTIME_DYLIBS "${ONNXRUNTIME_ROOT}/lib/*.dylib")
    if(ONNXRUNTIME_DYLIBS)
        add_custom_command(TARGET skey POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ONNXRUNTIME_DYLIBS} "${CMAKE_BINARY_DIR}/lib/")
    endif()
endif()

# Copiar modelo a model/
add_custom_command(TARGET skey POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/model"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/model/skey.onnx" "${CMAKE_BINARY_DIR}/model/skey.onnx"
)

message(STATUS "ONNX Runtime: ${ONNXRUNTIME_INCLUDE_DIR}")
message(STATUS "Output layout: build/skey + build/lib/ + build/model/")