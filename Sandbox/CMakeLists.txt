add_executable(Sandbox
    main.cpp
 "Game.cpp")

 target_sources(Sandbox PRIVATE
    Game.cpp
)

target_link_libraries(Sandbox
    PRIVATE
        TinyEngine
)

add_custom_command(TARGET Sandbox POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:Sandbox>/assets"
)
add_executable(Sandbox3D Showcase.cpp)
target_link_libraries(Sandbox3D PRIVATE TinyEngine)

if(TARGET assimp::assimp)
    add_executable(Portrait Portrait.cpp)
    target_link_libraries(Portrait PRIVATE TinyEngine)
    target_compile_definitions(Portrait PRIVATE PORTRAIT_DIR="assets/Portrait/")
endif()

if(TARGET assimp::assimp)
    add_executable(Trail Trail.cpp)
    target_link_libraries(Trail PRIVATE TinyEngine)
    if(WIN32)
        add_custom_command(TARGET Trail POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/Engine/assets" "$<TARGET_FILE_DIR:Trail>/assets"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/Assets/Player" "$<TARGET_FILE_DIR:Trail>/assets/Player"
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/Assets/Forest" "$<TARGET_FILE_DIR:Trail>/assets/Forest"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_BINARY_DIR}/Engine/trace.dxil" "${PROJECT_BINARY_DIR}/Engine/traceGI.dxil" "${PROJECT_BINARY_DIR}/Engine/filter.dxil" "${PROJECT_BINARY_DIR}/Engine/resolve.dxil" "${PROJECT_BINARY_DIR}/Engine/probes.dxil" "$<TARGET_FILE_DIR:Trail>/assets/shaders")
    endif()
    target_compile_definitions(Trail PRIVATE FOREST_DIR="assets/Forest/" PLAYER_MODEL="assets/Player/Ranger.glb")
endif()
