function(setup_libs TARGET_NAME)
    #omp
    #find_package(OpenMP REQUIRED)

    #if(OpenMP_CXX_FOUND)
    #    target_link_libraries(${TARGET_NAME} PUBLIC OpenMP::OpenMP_CXX)
    #endif()

    # if(MSVC)
    #     target_compile_options(${TARGET_NAME} PRIVATE /O2 /Oi)
    # else()
    #     target_compile_options(${TARGET_NAME} PRIVATE -O3 -march=native)
    # endif()

    #json
    target_include_directories(${TARGET_NAME} PRIVATE $ENV{VSCODE_LIBS}/nlohmann)

    #opencl
    find_package(OpenCL REQUIRED)
    if(OpenCL_FOUND)
        target_include_directories(${TARGET_NAME} PRIVATE ${OpenCL_INCLUDE_DIRS})
        target_link_libraries(${TARGET_NAME} PRIVATE ${OpenCL_LIBRARIES})
    else()
        message(ERROR "OpenCL not found!")
    endif()
endfunction()