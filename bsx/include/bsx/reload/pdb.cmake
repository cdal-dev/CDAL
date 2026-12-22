# Before each link of a live build: a PDB name no debugger has open. Older ones go when they can.
file(GLOB old "${folder}/${name}.*.pdb")
foreach(pdb IN LISTS old)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E rm -f "${pdb}" OUTPUT_QUIET ERROR_QUIET)
endforeach()
string(RANDOM LENGTH 8 ALPHABET "0123456789abcdef" nonce)
file(WRITE "${folder}/${name}.rsp" "/PDB:\"${folder}/${name}.${nonce}.pdb\"\n")
