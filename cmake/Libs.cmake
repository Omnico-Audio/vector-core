# JUCE and clap-juce-extensions for every plugin in this repo.
# Libraries are pinned to exact commits: JUCE 8.0.6, and the clap-juce-extensions
# commit that supports it on Linux. scripts/fetch-libs.sh puts them in libs/;
# if libs/ is missing, CMake downloads the same commits itself.
set(VC_JUCE_COMMIT "51a8a6d7aeae7326956d747737ccf1575e61e209")
set(VC_CLAP_JUCE_COMMIT "6da5b6dc5b3c342c99409410c2251c3f95a0b761")

if(EXISTS "${PROJECT_SOURCE_DIR}/libs/JUCE/CMakeLists.txt")
    add_subdirectory("${PROJECT_SOURCE_DIR}/libs/JUCE" "${CMAKE_BINARY_DIR}/libs/JUCE")
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        ${VC_JUCE_COMMIT})
    FetchContent_MakeAvailable(JUCE)
endif()

if(EXISTS "${PROJECT_SOURCE_DIR}/libs/clap-juce-extensions/CMakeLists.txt")
    add_subdirectory("${PROJECT_SOURCE_DIR}/libs/clap-juce-extensions" "${CMAKE_BINARY_DIR}/libs/clap-juce-extensions")
else()
    include(FetchContent)
    FetchContent_Declare(clap_juce_extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG        ${VC_CLAP_JUCE_COMMIT}
        GIT_SUBMODULES_RECURSE ON)
    FetchContent_MakeAvailable(clap_juce_extensions)
endif()

