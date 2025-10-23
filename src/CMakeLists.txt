add_library(rdt_lib rdt.c)

# Ensure the library knows where its headers are
target_include_directories(rdt_lib PUBLIC ${CMAKE_SOURCE_DIR}/include)