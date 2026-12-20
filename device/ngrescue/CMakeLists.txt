# ngrescue.mdl: frees the phone's internal memory (C:) from the memory card
# at boot, to recover a phone that shows a white screen because C: is full.
# See README.md.
#
#   cmake --preset ngage-release
#   cmake --build out/build/ngage-release
#
# Copy out/build/ngage-release/ngrescue.mdl to E:\system\recogs\ on a card.
cmake_minimum_required(VERSION 3.19)
project(ngrescue CXX)

# A recognizer plug-in: a DLL with UID2 KUidRecognizer that exports
# CreateRecognizer() at ordinal 1, which apparc calls at every boot.
add_executable(ngrescue src/ngrescue.cpp)
ngage_gcc2_sources(src/ngrescue.cpp)
set_target_properties(ngrescue PROPERTIES SUFFIX ".mdl")
target_compile_definitions(ngrescue PRIVATE __DLL__)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ngrescue.exports" "CreateRecognizer__Fv\n")
target_link_options(ngrescue PRIVATE --dll "--uid2=0x10003A19" "--uid3=0x0E4E5051"
                    "--exports=${CMAKE_CURRENT_BINARY_DIR}/ngrescue.exports")
target_link_libraries(ngrescue PRIVATE apmime efsrv)
