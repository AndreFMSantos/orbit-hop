# cmake -P: turns a binary file into a C++ source with its bytes (the fonts are embedded, so no path is needed at run time)
file(READ ${INPUT} hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE ${OUTPUT} "extern const unsigned char ${SYMBOL}[];\nextern const unsigned long long ${SYMBOL}_size;\nconst unsigned char ${SYMBOL}[] = {${bytes}};\nconst unsigned long long ${SYMBOL}_size = sizeof(${SYMBOL});\n")
