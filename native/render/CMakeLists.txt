cmake_minimum_required(VERSION 3.22)
project(pact_present LANGUAGES C CXX)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
include(FetchContent)

if(ANDROID)
    # The Android host packages the Khronos loader AAR for both APK flavors.
    find_package(OpenXR REQUIRED CONFIG)
elseif(WIN32)
    # Embed the loader on Windows so the flat build needs no XR installation.
    set(BUILD_TESTS OFF)
    set(BUILD_API_LAYERS OFF)
    set(BUILD_CONFORMANCE_TESTS OFF)
    set(BUILD_SDK_TESTS OFF)
    set(DYNAMIC_LOADER OFF)
    set(BUILD_WITH_SYSTEM_JSONCPP OFF)
    FetchContent_Declare(pact_openxr
        URL https://codeload.github.com/KhronosGroup/OpenXR-SDK/zip/refs/tags/release-1.1.54
        URL_HASH SHA256=2722e252af11acef581eb746f40d98c772258cfdd35d9f4b9b6e5ac8776407bf)
    FetchContent_MakeAvailable(pact_openxr)
else()
    message(FATAL_ERROR "The native presentation layer requires Windows or Android.")
endif()
add_library(pact_present STATIC presentation.cpp xr_projection.cpp xr_input.cpp xr_gaze.cpp ../geometry/geometry.cpp)
target_compile_features(pact_present PUBLIC cxx_std_17)
target_include_directories(pact_present PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(pact_present PRIVATE OpenXR::openxr_loader)
target_compile_definitions(pact_present PRIVATE XR_USE_GRAPHICS_API_VULKAN)
if(ANDROID)
    target_compile_definitions(pact_present PRIVATE VK_USE_PLATFORM_ANDROID_KHR XR_USE_PLATFORM_ANDROID)
    target_link_libraries(pact_present PRIVATE android vulkan)
elseif(WIN32)
    # volk resolves the Vulkan loader shipped with the graphics driver.
    FetchContent_Declare(pact_vk_headers
        URL https://codeload.github.com/KhronosGroup/Vulkan-Headers/zip/refs/tags/v1.4.350
        URL_HASH SHA256=92b80c2d746297e1856e2864e1e244ca116de20d72c728f33596aaa79120d565)
    FetchContent_MakeAvailable(pact_vk_headers)
    set(VOLK_STATIC_DEFINES VK_USE_PLATFORM_WIN32_KHR)
    set(VOLK_PULL_IN_VULKAN OFF)
    FetchContent_Declare(pact_volk
        URL https://codeload.github.com/zeux/volk/zip/refs/tags/1.4.350
        URL_HASH SHA256=da737c3ea86880a4a9bbede7696e46955425d7ed373b7b2225c5bf2f23343e60)
    FetchContent_MakeAvailable(pact_volk)
    target_link_libraries(volk PUBLIC Vulkan::Headers)
    target_link_libraries(pact_present PRIVATE volk)
    target_compile_definitions(pact_present PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
