# ngfill: fills the phone's internal memory (C:) to model the white screen
# a real N-Gage shows when C: is full. See README.md.
#
#   cmake --preset ngage-release
#   cmake --build out/build/ngage-release
cmake_minimum_required(VERSION 3.19)
project(ngfill C CXX)

add_executable(ngfill src/ngfill.cpp)
ngage_gcc2_sources(src/ngfill.cpp)
ngage_exe(ngfill UID3 0x0E4E5050 STACK 0x4000 HEAP 0x1000 0x100000)
target_link_options(ngfill PRIVATE "--uid2=0")
target_link_libraries(ngfill PRIVATE efsrv)
