file(REMOVE_RECURSE "${stage}")
file(COPY "${gear}/CMakeLists.txt" "${gear}/source" "${gear}/doc" "${gear}/scripts"
     DESTINATION "${stage}" PATTERN ".git" EXCLUDE)
