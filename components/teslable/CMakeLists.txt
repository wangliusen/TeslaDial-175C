# TeslaBLE v6.7.0 with pinned nanopb and inbound zlib support.
file(GLOB_RECURSE TBL_SOURCES "src/*.cpp" "generated/src/*.c" "nanopb/*.c")
idf_component_register(SRCS ${TBL_SOURCES} INCLUDE_DIRS "include" "generated/include" "nanopb" REQUIRES mbedtls)
target_compile_definitions(${COMPONENT_LIB} PUBLIC TESLABLE_HAS_ZLIB=1 TESLA_BLE_LOG_LEVEL=0)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error=missing-field-initializers)
