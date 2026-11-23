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

add_executable(vdaily_backend ${BACKEND_PROD_SRC})
target_include_directories(vdaily_backend PRIVATE src)
target_link_libraries(vdaily_backend PRIVATE Drogon::Drogon)

install(TARGETS vdaily_backend RUNTIME DESTINATION bin)

# Unit tests, opt-in: cmake -DBUILD_TESTING=ON
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests/unit)
endif()
