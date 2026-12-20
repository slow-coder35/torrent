cmake_minimum_required(VERSION 3.16)
project(torrent LANGUAGES CXX)

find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)

add_executable(torrent
    app_v2/main.cpp
    app_v2/file_io.cpp
    app_v2/peerconnection.cpp
)

target_compile_features(torrent PRIVATE cxx_std_17)
target_link_libraries(torrent PRIVATE OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
