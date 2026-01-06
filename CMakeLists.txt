cmake_minimum_required(VERSION 4.0)
project(MPS_Jpeg_Decoder)

set(CMAKE_CXX_STANDARD 26)

# Find and enable OpenMP for CPU parallelization
find_package(OpenMP)
if(OpenMP_CXX_FOUND)
    message(STATUS "OpenMP found - parallel mode will be available")
else()
    message(STATUS "OpenMP not found - only sequential mode will be available")
endif()

add_executable(
        MPS_Jpeg_Decoder
        main.cpp
        src/main/Application.cpp
        src/main/domain/entities/HuffmanTreeNode.cpp
        src/main/domain/entities/HuffmanTreeNode.h
        src/main/domain/entities/HuffmanTree.cpp
        src/main/domain/entities/HuffmanTree.h
        src/main/domain/entities/BitStream.cpp
        src/main/domain/entities/BitStream.h)

# Link OpenMP if available
if(OpenMP_CXX_FOUND)
    target_link_libraries(MPS_Jpeg_Decoder PUBLIC OpenMP::OpenMP_CXX)
endif()
