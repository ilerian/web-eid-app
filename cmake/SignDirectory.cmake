# Authenticode-signs every PE file below DIR that does not already carry a valid signature.
#
# Expected variables (set by the generated wrapper script, see src/app/CMakeLists.txt):
#   DIR      directory to scan recursively for *.dll and *.exe
#   SIGNCMD  signtool command line as a CMake list, e.g. signtool.exe;sign;/a;/fd;SHA256;...
#
# Files that already verify against the default Authenticode policy (VC runtime, vendor
# card libraries, Microsoft redistributables) are skipped so their original signature is
# kept intact. Everything else is signed in one signtool invocation.

if(NOT DIR OR NOT SIGNCMD)
    message(FATAL_ERROR "SignDirectory.cmake requires DIR and SIGNCMD")
endif()

# Elements of SIGNCMD may contain spaces (e.g. DIGPASS="/p secret"); re-split them the way a
# shell would so signtool receives separate arguments.
list(JOIN SIGNCMD " " SIGNCMD_STRING)
separate_arguments(SIGNCMD WINDOWS_COMMAND "${SIGNCMD_STRING}")

file(GLOB_RECURSE PE_FILES LIST_DIRECTORIES false "${DIR}/*.dll" "${DIR}/*.exe")
if(NOT PE_FILES)
    message(FATAL_ERROR "SignDirectory.cmake found no PE files under ${DIR}")
endif()

set(UNSIGNED_FILES)
foreach(file IN LISTS PE_FILES)
    execute_process(
        COMMAND signtool.exe verify /pa /q "${file}"
        RESULT_VARIABLE verify_result
        OUTPUT_QUIET ERROR_QUIET
    )
    if(verify_result EQUAL 0)
        message(STATUS "Already signed, skipping: ${file}")
    else()
        list(APPEND UNSIGNED_FILES "${file}")
    endif()
endforeach()

if(NOT UNSIGNED_FILES)
    message(STATUS "All files under ${DIR} are already signed")
    return()
endif()

list(JOIN UNSIGNED_FILES "\n  " listing)
message(STATUS "Signing:\n  ${listing}")
# Run through cmd: execute_process starts its child with a hidden window, which makes the
# token's PIN dialog fail with 0x800704c7 (cancelled) when signtool is launched directly.
execute_process(
    COMMAND cmd /c ${SIGNCMD} ${UNSIGNED_FILES}
    RESULT_VARIABLE sign_result
)
if(NOT sign_result EQUAL 0)
    message(FATAL_ERROR "signtool failed with exit code ${sign_result}")
endif()
