set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=c++17")
set(PLUGIN "Git")

set(
        SRC
        plugin.cpp
        git.cpp
        utils.h
        error.h
        jobs/clonejob.cpp
        jobs/gitjob.cpp
        jobs/pulljob.cpp
)

set(CMAKE_AUTOMOC ON)

execute_process(
        COMMAND dpkg-architecture -qDEB_HOST_MULTIARCH
        OUTPUT_VARIABLE ARCH_TRIPLET
        OUTPUT_STRIP_TRAILING_WHITESPACE
)

if(ARCH_TRIPLET STREQUAL "")
    set(ARCH_TRIPLET x86_64-linux-gnu)
endif()

add_library(${PLUGIN} MODULE ${SRC})
set_target_properties(${PLUGIN} PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${PLUGIN})
qt5_use_modules(${PLUGIN} Qml Quick DBus)


# The libssh2 of the 20.04 SDK (1.8.0, libgcrypt backend) cannot negotiate with
# current OpenSSH servers, so a newer libssh2 is built with Clickable and bundled.
# It keeps the libssh2.so.1 soname, so the system libgit2 loads it at runtime.
set(LIBSSH2_INSTALL_DIR "${CMAKE_SOURCE_DIR}/build/${ARCH_TRIPLET}/libssh2/install")

find_library(LIBGIT2_LIBRARY NAMES git2)
find_path(LIBSSH2_INCLUDE_DIR libssh2.h PATHS "${LIBSSH2_INSTALL_DIR}/include" NO_DEFAULT_PATH)
find_library(LIBSSH2_LIBRARY NAMES ssh2 PATHS "${LIBSSH2_INSTALL_DIR}/lib" NO_DEFAULT_PATH)
if(NOT LIBSSH2_INCLUDE_DIR OR NOT LIBSSH2_LIBRARY)
    message(FATAL_ERROR "Missing libssh2 in ${LIBSSH2_INSTALL_DIR}. Initialize the Git submodules and build libssh2 for the target architecture with Clickable; see README.md, Build & Tests.")
endif()
if(NOT LIBGIT2_LIBRARY)
    message(FATAL_ERROR "libgit2 development library is required")
endif()
target_include_directories(${PLUGIN} PRIVATE ${LIBSSH2_INCLUDE_DIR})
target_link_libraries(${PLUGIN} ${LIBGIT2_LIBRARY} ${LIBSSH2_LIBRARY})


set(QT_IMPORTS_DIR "/lib/${ARCH_TRIPLET}")
install(TARGETS ${PLUGIN} DESTINATION ${QT_IMPORTS_DIR}/${PLUGIN}/)
install(FILES qmldir DESTINATION ${QT_IMPORTS_DIR}/${PLUGIN}/)
