# cmake -DIN=<file> -DOUT=<header> -DSYM=<name> -P bin2h.cmake
file(READ "${IN}" hex HEX)
string(LENGTH "${hex}" n)
math(EXPR bytes "${n} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," body "${hex}")
string(REGEX REPLACE "((0x..,){16})" "\\1\n" body "${body}")
file(WRITE "${OUT}" "/* Generated from ${IN}. Do not edit. */\nstatic const unsigned char ${SYM}[${bytes}] = {\n${body}\n};\n")
