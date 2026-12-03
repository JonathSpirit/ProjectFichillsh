cmake_minimum_required(VERSION 3.23)
project(Fichillsh VERSION 0.4.0)

include(FetchContent)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(PROJECT_CLIENT ${PROJECT_NAME}_client)
set(PROJECT_SERVER ${PROJECT_NAME}_server)

#Check for architecture
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(ARCH 64)
else()
    set(ARCH 32)
endif()

find_package(FastEngine REQUIRED)

#Linux: the executables and libraries search their shared libraries next to them,
#must be set before fetching GRUpdater so its library gets it too
if (UNIX AND NOT APPLE)
    set(CMAKE_INSTALL_RPATH "$ORIGIN")
    set(ProjectRuntimeDependencySet RUNTIME_DEPENDENCY_SET ProjectRuntimeDependencies)
endif()

#Fetch GRUpdater
FetchContent_Declare(
        GRUpdater
        GIT_REPOSITORY https://github.com/JonathSpirit/GRUpdater.git
        GIT_TAG master
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(GRUpdater)

#Fetch box2d
FetchContent_Declare(
        box2d
        GIT_REPOSITORY https://github.com/erincatto/box2d.git
        GIT_TAG f0763aca7d4dfa8f1c19c2c4a9e66fa6e93ea32e
        EXCLUDE_FROM_ALL
)

set(BOX2D_SAMPLES OFF)
set(BOX2D_BENCHMARKS OFF)
set(BOX2D_DOCS OFF)
set(BOX2D_PROFILE OFF)
set(BOX2D_VALIDATE ON)
set(BOX2D_UNIT_TESTS OFF)

FetchContent_MakeAvailable(box2d)

set(CMAKE_DEBUG_POSTFIX "${ARCH}_d")
set(CMAKE_RELEASE_POSTFIX "${ARCH}")

#Executable
add_executable(${PROJECT_CLIENT})
target_sources(${PROJECT_CLIENT} PRIVATE client/main.cpp)
target_sources(${PROJECT_CLIENT} PRIVATE client/game.cpp client/game.hpp)
target_sources(${PROJECT_CLIENT} PRIVATE client/fish.cpp client/fish.hpp)
target_sources(${PROJECT_CLIENT} PRIVATE client/ducky.cpp client/ducky.hpp)
target_sources(${PROJECT_CLIENT} PRIVATE client/seller.cpp client/seller.hpp)

target_sources(${PROJECT_CLIENT} PRIVATE share/network.hpp)
target_sources(${PROJECT_CLIENT} PRIVATE share/player.cpp share/player.hpp)

add_executable(${PROJECT_SERVER})
target_sources(${PROJECT_SERVER} PRIVATE server/main.cpp)

target_sources(${PROJECT_SERVER} PRIVATE share/network.hpp)
target_sources(${PROJECT_SERVER} PRIVATE share/player.cpp share/player.hpp)

#Version, single source of truth is the project() call above (also read by fgeDeploy)
target_compile_definitions(${PROJECT_CLIENT} PRIVATE
        F_TAG_MAJOR=${PROJECT_VERSION_MAJOR}
        F_TAG_MINOR=${PROJECT_VERSION_MINOR}
        F_TAG_PATCH=${PROJECT_VERSION_PATCH})

#Dependencies
add_dependencies(${PROJECT_CLIENT} box2d GRUpdater GRUpdaterCmd)

target_link_libraries(${PROJECT_CLIENT} PRIVATE FastEngine::FastEngine)
target_link_libraries(${PROJECT_CLIENT} PRIVATE box2d GRUpdater)

target_include_directories(${PROJECT_CLIENT} PRIVATE ${GRUpdater_SOURCE_DIR})

target_link_libraries(${PROJECT_SERVER} PRIVATE FastEngine::FastEngineServer)

#Check for release
if (WIN32 AND CMAKE_BUILD_TYPE STREQUAL "Release")
    target_link_options(${PROJECT_CLIENT} PRIVATE "-mwindows")
endif()

#Resources
add_custom_command(TARGET ${PROJECT_CLIENT} PRE_BUILD
        COMMAND ${CMAKE_COMMAND} -E create_symlink
        ${CMAKE_SOURCE_DIR}/resources
        ${CMAKE_CURRENT_BINARY_DIR}/resources
        BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/resources
        VERBATIM)

if(WIN32)
    set(FGE_LINK_SERVER_LIBRARIES "FastEngine::FastEngineServer;SDL3::SDL3;SDL3_image::SDL3_image")
    set(FGE_LINK_CLIENT_LIBRARIES "FastEngine::FastEngine;SDL3::SDL3;SDL3_image::SDL3_image;SDL3_mixer::SDL3_mixer;GRUpdater")

    foreach (FGE_LINK_LIBRARY ${FGE_LINK_CLIENT_LIBRARIES})
        add_custom_command(TARGET ${PROJECT_CLIENT} PRE_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:${FGE_LINK_LIBRARY}>
                $<TARGET_FILE_DIR:${PROJECT_CLIENT}>)
    endforeach()

    foreach (FGE_LINK_LIBRARY ${FGE_LINK_SERVER_LIBRARIES})
        add_custom_command(TARGET ${PROJECT_SERVER} PRE_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:${FGE_LINK_LIBRARY}>
                $<TARGET_FILE_DIR:${PROJECT_SERVER}>)
    endforeach()
endif()

#Installation
include(GNUInstallDirs)

set(ProjectInstallBinDir ${PROJECT_NAME})

install(TARGETS ${PROJECT_CLIENT} ${ProjectRuntimeDependencySet} RUNTIME DESTINATION ${ProjectInstallBinDir})
install(TARGETS ${PROJECT_SERVER} ${ProjectRuntimeDependencySet} RUNTIME DESTINATION ${ProjectInstallBinDir})
install(DIRECTORY ${CMAKE_SOURCE_DIR}/resources DESTINATION ${ProjectInstallBinDir})
install(FILES ${CMAKE_SOURCE_DIR}/README.md DESTINATION ${ProjectInstallBinDir})
install(FILES ${CMAKE_SOURCE_DIR}/LICENSE DESTINATION ${ProjectInstallBinDir})
install(FILES ${CMAKE_SOURCE_DIR}/RESOURCES_LICENSE DESTINATION ${ProjectInstallBinDir})
install(FILES ${CMAKE_SOURCE_DIR}/dynamicFiles.json DESTINATION ${ProjectInstallBinDir})
install(FILES ${CMAKE_SOURCE_DIR}/server.json DESTINATION ${ProjectInstallBinDir})

install(TARGETS GRUpdater ${ProjectRuntimeDependencySet} RUNTIME DESTINATION ${ProjectInstallBinDir} LIBRARY DESTINATION ${ProjectInstallBinDir})
install(TARGETS GRUpdaterCmd ${ProjectRuntimeDependencySet} RUNTIME DESTINATION ${ProjectInstallBinDir})

#Install all dlls dependencies on windows
if(WIN32)
    foreach (FGE_LINK_LIBRARY ${FGE_LINK_CLIENT_LIBRARIES})
        install(FILES $<TARGET_FILE:${FGE_LINK_LIBRARY}> DESTINATION ${ProjectInstallBinDir})
    endforeach()
    foreach (FGE_LINK_LIBRARY ${FGE_LINK_SERVER_LIBRARIES})
        install(FILES $<TARGET_FILE:${FGE_LINK_LIBRARY}> DESTINATION ${ProjectInstallBinDir})
    endforeach()
endif()

#Install all shared libraries dependencies on linux (FastEngine, SDL3, OpenSSL, libzip, ...)
#except the ones that must come from the user system (glibc, libstdc++, libgcc)
if (UNIX AND NOT APPLE)
    install(RUNTIME_DEPENDENCY_SET ProjectRuntimeDependencies
            DIRECTORIES
                $<TARGET_FILE_DIR:FastEngine::FastEngine>
                $<TARGET_FILE_DIR:SDL3::SDL3-shared>
                $<TARGET_FILE_DIR:SDL3_image::SDL3_image-shared>
                $<TARGET_FILE_DIR:SDL3_mixer::SDL3_mixer-shared>
                $<TARGET_FILE_DIR:GRUpdater>
            PRE_EXCLUDE_REGEXES
                "^ld-linux" "^libc\\.so" "^libm\\.so" "^libdl\\.so" "^libpthread\\.so" "^librt\\.so"
                "^libresolv\\.so" "^libutil\\.so" "^libstdc\\+\\+\\.so" "^libgcc_s\\.so"
            LIBRARY DESTINATION ${ProjectInstallBinDir})
endif()
