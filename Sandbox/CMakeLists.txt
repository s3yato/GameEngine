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
    target_compile_definitions(Portrait PRIVATE PORTRAIT_DIR="${PROJECT_SOURCE_DIR}/Assets/Portrait/")
endif()

if(TARGET assimp::assimp)
    add_executable(Trail Trail.cpp)
    target_link_libraries(Trail PRIVATE TinyEngine)
    target_compile_definitions(Trail PRIVATE FOREST_DIR="${PROJECT_SOURCE_DIR}/Assets/Forest/" PLAYER_MODEL="${PROJECT_SOURCE_DIR}/Assets/Player/Ranger.glb")
endif()

add_executable(PhysicsPlayground ../Engine/starter/physics.cpp)
target_link_libraries(PhysicsPlayground PRIVATE Atlas::Engine)
