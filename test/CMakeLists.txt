include(FetchContent)
find_package(GTest QUIET)
if (NOT GTest_FOUND)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
            googletest
            URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(googletest)
endif ()
include(GoogleTest)

add_executable(hwinfo_tests
        apple_models_test.cpp
        block_test.cpp
        dmi_test.cpp
        mount_test.cpp
        error_test.cpp
        units_test.cpp
        uuid_test.cpp
        strings_test.cpp
        procfs_test.cpp
        core_types_test.cpp
        smbios_test.cpp
        gpu_test.cpp
        gpu_merge_test.cpp
        ${PROJECT_SOURCE_DIR}/src/common/gpu/intel.cpp
        ${PROJECT_SOURCE_DIR}/src/common/gpu/merge.cpp
        ${PROJECT_SOURCE_DIR}/src/common/gpu/nvidia.cpp
        pci_test.cpp
        power_test.cpp
        monitor_test.cpp
        smoke_test.cpp
        virtualization_test.cpp
        vulnerability_test.cpp
)
target_include_directories(hwinfo_tests PRIVATE ${PROJECT_SOURCE_DIR}/src ${PROJECT_SOURCE_DIR}/third_party)
target_link_libraries(hwinfo_tests PRIVATE lfreist-hwinfo::hwinfo GTest::gtest_main)
if (APPLE)
    target_link_libraries(hwinfo_tests PRIVATE "-framework IOKit" "-framework CoreFoundation")
endif ()
foreach (component battery computer cpu disk gpu mainboard os ram network npu)
    if (TARGET hwinfo_${component})
        string(TOUPPER ${component} COMPONENT)
        target_compile_definitions(hwinfo_tests PRIVATE HWINFO_HAS_${COMPONENT})
    endif ()
endforeach ()
gtest_discover_tests(hwinfo_tests DISCOVERY_MODE PRE_TEST)

if (TARGET hwinfo_npu AND NOT APPLE)
    add_library(npu_fake_loader SHARED npu_fake_loader.cpp)
    target_compile_features(npu_fake_loader PRIVATE cxx_std_23)
    target_include_directories(npu_fake_loader PRIVATE ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/src)
    set_target_properties(npu_fake_loader PROPERTIES OUTPUT_NAME ze_loader SOVERSION 1
            RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/npu_fake>"
            LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/npu_fake>")
    add_executable(npu_backend_tests npu_backend_test.cpp)
    target_include_directories(npu_backend_tests PRIVATE ${PROJECT_SOURCE_DIR}/include)
    target_link_libraries(npu_backend_tests PRIVATE hwinfo_npu npu_fake_loader GTest::gtest_main)
    set_target_properties(npu_backend_tests PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/npu_fake>")
    get_target_property(NPU_LIBRARY_TYPE hwinfo_npu TYPE)
    if (WIN32 AND NPU_LIBRARY_TYPE STREQUAL "SHARED_LIBRARY")
        add_custom_command(TARGET npu_backend_tests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:hwinfo_npu> $<TARGET_FILE_DIR:npu_backend_tests>)
    endif ()
    gtest_discover_tests(npu_backend_tests DISCOVERY_MODE PRE_TEST)
endif ()
