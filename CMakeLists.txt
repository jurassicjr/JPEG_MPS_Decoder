cmake_minimum_required(VERSION 4.0)
project(MPS_Jpeg_Decoder)

set(CMAKE_CXX_STANDARD 26)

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
