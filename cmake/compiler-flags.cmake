add_compile_options(
    -fno-exceptions
    -fno-rtti
    -fvisibility=hidden
    -ffunction-sections
    -fdata-sections
)

if(CMAKE_BUILD_TYPE STREQUAL Debug)
    add_compile_options(
        -g
        -O0
        -fno-omit-frame-pointer
    )
else()
    add_compile_options(
        -O3
        -ffast-math
        -funroll-loops
        -fomit-frame-pointer
    )
endif()

add_link_options(
    -Wl,-O1
    -Wl,--as-needed
    -Wl,--gc-sections
    -Wl,-z,defs
)
