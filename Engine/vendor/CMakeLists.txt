# Local MIT source archive from jrouwe/JoltPhysics v5.3.0 (Jolt/, Build/CMakeLists.txt, LICENSE).
# Keep upstream build flags scoped to this directory.
if(NOT TARGET Jolt)
    set(root "${CMAKE_CURRENT_BINARY_DIR}/src")
    set(archive "${CMAKE_CURRENT_SOURCE_DIR}/Jolt-5.3.0.tar.gz")
    if(NOT EXISTS "${root}/Jolt/Jolt.cmake" OR "${archive}" IS_NEWER_THAN "${root}/stamp")
        file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${root}")
        file(TOUCH "${root}/stamp")
    endif()
    foreach(flag OVERRIDE_CXX_FLAGS ENABLE_INSTALL ENABLE_ALL_WARNINGS INTERPROCEDURAL_OPTIMIZATION
                 GENERATE_DEBUG_SYMBOLS DEBUG_RENDERER_IN_DEBUG_AND_RELEASE PROFILER_IN_DEBUG_AND_RELEASE
                 USE_STATIC_MSVC_RUNTIME_LIBRARY USE_AVX USE_AVX2 USE_F16C USE_FMADD USE_LZCNT USE_TZCNT)
        set(${flag} OFF)
    endforeach()
    set(CPP_RTTI_ENABLED ON)
    add_subdirectory("${root}/Build" jolt EXCLUDE_FROM_ALL)
endif()
