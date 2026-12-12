cmake_minimum_required(VERSION 3.20)
project(vdaily_tgbot CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)
# GCC 12 false positive inside libstdc++ <bits/char_traits.h> (fixed in GCC 13).
add_compile_options(-Wno-restrict)

# Drogon brings in JsonCpp and OpenSSL. The bot has no database (docs/architecture.md).
find_package(Drogon CONFIG REQUIRED)

# Texts the bot sends live in resources/ and are compiled into the binary.
set(RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/resources)
set(EMBED_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedResources.cmake)
file(GLOB_RECURSE RES_FILES CONFIGURE_DEPENDS "${RES_DIR}/messages/*.txt" "${RES_DIR}/data/*.tsv")
set(GEN_RESOURCES ${CMAKE_CURRENT_BINARY_DIR}/EmbeddedResources.cc)
add_custom_command(
    OUTPUT ${GEN_RESOURCES}
    COMMAND ${CMAKE_COMMAND}
            -DRES_DIR=${RES_DIR}
            -DOUT_FILE=${GEN_RESOURCES}
            -DNAMESPACE=vdaily::tgbot::resources
            -DHEADER=resources/EmbeddedResources.h
            -DSTRUCT=ResourceEntry
            -DCATEGORIES=kMessages|msg|kMessagesCount|messages/*.txt@kData|dat|kDataCount|data/*.tsv
            -P ${EMBED_SCRIPT}
    DEPENDS ${RES_FILES} ${EMBED_SCRIPT}
    COMMENT "Embedding tgbot resources"
    VERBATIM
)

# Everything but main.cc, shared by the binary and the unit tests.
file(GLOB_RECURSE TGBOT_LIB_SRC CONFIGURE_DEPENDS "src/*.cc")
list(REMOVE_ITEM TGBOT_LIB_SRC ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cc)
add_library(vdaily_tgbot_lib STATIC ${TGBOT_LIB_SRC} ${GEN_RESOURCES})
target_include_directories(vdaily_tgbot_lib PUBLIC src)
target_link_libraries(vdaily_tgbot_lib PUBLIC Drogon::Drogon)

add_executable(vdaily_tgbot src/main.cc)
target_link_libraries(vdaily_tgbot PRIVATE vdaily_tgbot_lib)

install(TARGETS vdaily_tgbot RUNTIME DESTINATION bin)

# Unit tests, opt-in: cmake -DBUILD_TESTING=ON
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests/unit)
endif()
