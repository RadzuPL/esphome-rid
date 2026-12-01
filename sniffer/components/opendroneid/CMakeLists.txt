# Thin ESP-IDF wrapper around the upstream opendroneid-core-c (Apache-2.0),
# pulled in as a git submodule. Only the decoder library is built.
idf_component_register(
    SRCS "opendroneid-core-c/libopendroneid/opendroneid.c"
         "opendroneid-core-c/libopendroneid/wifi.c"
    INCLUDE_DIRS "opendroneid-core-c/libopendroneid"
)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-function -Wno-format-truncation
    # upstream printf debug helpers use %u for uint32_t (long on Xtensa/RISC-V newlib)
    -Wno-format)
