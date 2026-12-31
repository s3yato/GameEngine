cmake_minimum_required(VERSION 3.20)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(AtlasEngine LANGUAGES C CXX)
endif()
# The engine can also be the only subdirectory of a client application.
if(NOT TARGET OpenGL::GL)
    find_package(OpenGL REQUIRED)
endif()
set(atlas_libs "${CMAKE_CURRENT_SOURCE_DIR}/../libraries")
if(NOT TARGET glfw)
    if(EXISTS "${atlas_libs}/glfw/CMakeLists.txt")
        add_subdirectory("${atlas_libs}/glfw" deps/glfw)
    else()
        find_package(glfw3 3.3 REQUIRED)
    endif()
endif()
if(NOT TARGET glad)
    add_subdirectory("${atlas_libs}/glad" deps/glad)
endif()
if(NOT TARGET assimp::assimp)
    find_package(assimp CONFIG QUIET)
endif()

add_library(TinyEngine STATIC
    src/App3D.cpp
    src/Application.cpp
    src/scene/Campaign.cpp
    src/scene/CityDistrict.cpp
    src/scene/FieldPack.cpp
    src/scene/Woodland.cpp
    src/Window.cpp
    src/GLFWContext.cpp
    src/Time.cpp
    src/Math/Transform.cpp
    src/Math/Matrix4.cpp
    src/render/Render.cpp
    src/render/Renderer3D.cpp
    src/render/RayVolume.cpp
    src/render/SurfaceBVH.cpp
    src/render/Mesh3D.cpp
    src/render/Mesh.cpp
    src/render/Material.cpp
    src/graphics/Shader.cpp
    src/input/Input.cpp
    src/render/Camera2D.cpp
    src/graphics/StbImage.cpp
    src/graphics/Texture.cpp
    src/graphics/SpriteBatch.cpp
)

add_library(Atlas::Engine ALIAS TinyEngine)
target_compile_features(TinyEngine PUBLIC cxx_std_20)

target_compile_definitions(TinyEngine
    PUBLIC GLFW_INCLUDE_NONE
    PRIVATE ATLAS_WALKER_MODEL="${CMAKE_CURRENT_SOURCE_DIR}/assets/people/Walker.glb"
    PRIVATE ATLAS_URBAN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/urban"
    PRIVATE ATLAS_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders"
)

target_include_directories(TinyEngine
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../libraries/stb_image
)

target_link_libraries(TinyEngine
    PUBLIC
        glfw
        glad
        OpenGL::GL
)
if(TARGET assimp::assimp)
    target_sources(TinyEngine PRIVATE src/render/Model3D.cpp src/render/Rig.cpp)
    target_link_libraries(TinyEngine PRIVATE assimp::assimp)
    target_compile_definitions(TinyEngine PUBLIC ATLAS_HAS_ASSIMP)
endif()

add_subdirectory(vendor)
target_link_libraries(TinyEngine PRIVATE Jolt)
target_sources(TinyEngine PRIVATE src/physics/PhysicsWorld.cpp)

option(ATLAS_DXR "Build the Windows DXR city renderer" ${WIN32})
if(WIN32 AND ATLAS_DXR)
    find_program(ATLAS_DXC dxc HINTS
        "C:/Program Files (x86)/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
        "$ENV{WindowsSdkDir}/bin/$ENV{WindowsSDKVersion}/x64")
    if(NOT ATLAS_DXC)
        message(STATUS "DXC not found, using OpenGL")
        return()
    endif()
    target_sources(TinyEngine PRIVATE src/render/DxrCity.cpp)
    target_link_libraries(TinyEngine PRIVATE d3d12 dxgi)
    target_compile_definitions(TinyEngine PUBLIC ATLAS_HAS_DXR PRIVATE ATLAS_DXIL_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    set(dxr_src "${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/CityDXR.hlsl")
    foreach(entry trace traceGI filter resolve probes)
        set(binary "${CMAKE_CURRENT_BINARY_DIR}/${entry}.dxil")
        add_custom_command(OUTPUT "${binary}"
            COMMAND "${ATLAS_DXC}" -T cs_6_5 -E ${entry} -O3 -Fo "${binary}" "${dxr_src}"
            DEPENDS "${dxr_src}" VERBATIM)
        target_sources(TinyEngine PRIVATE "${binary}")
    endforeach()
endif()
