cmake_minimum_required(VERSION 3.20)
project(vdaily_backend CXX)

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

# Drogon brings in JsonCpp, OpenSSL and libpq through its exported targets.
find_package(Drogon CONFIG REQUIRED)

file(GLOB_RECURSE BACKEND_PROD_SRC CONFIGURE_DEPENDS "src/*.cc")

# The extraction prompt lives in resources/ and is compiled into the binary.
set(EXTRACT_PROMPT ${CMAKE_CURRENT_SOURCE_DIR}/resources/extract_prompt.txt)
set(EMBED_TEXT ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedText.cmake)
set(GEN_PROMPT ${CMAKE_CURRENT_BINARY_DIR}/generated/ExtractPrompt.cc)
add_custom_command(
    OUTPUT ${GEN_PROMPT}
    COMMAND ${CMAKE_COMMAND} -DTEXT_FILE=${EXTRACT_PROMPT} -DOUT_FILE=${GEN_PROMPT} -P ${EMBED_TEXT}
    DEPENDS ${EXTRACT_PROMPT} ${EMBED_TEXT}
    COMMENT "Embedding the extraction prompt"
    VERBATIM
)
# A library of its own so the unit tests can check the shipped prompt too.
add_library(vdaily_extract_prompt STATIC ${GEN_PROMPT})
target_include_directories(vdaily_extract_prompt PUBLIC src)
target_link_libraries(vdaily_extract_prompt PUBLIC Drogon::Drogon)

add_executable(vdaily_backend ${BACKEND_PROD_SRC})
target_include_directories(vdaily_backend PRIVATE src)
target_link_libraries(vdaily_backend PRIVATE Drogon::Drogon vdaily_extract_prompt)

install(TARGETS vdaily_backend RUNTIME DESTINATION bin)

# Unit tests, opt-in: cmake -DBUILD_TESTING=ON
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests/unit)
endif()
