# SPDX-License-Identifier: GPL-2.0-or-later
# Fails if PROGRAM takes a function from the real ALSA library that could reach a
# device. Usage: cmake -DNM=nm -DPROGRAM=file -P check_alsa_symbols.cmake
execute_process(COMMAND ${NM} -D --undefined-only ${PROGRAM}
    OUTPUT_VARIABLE symbols COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "snd_[A-Za-z0-9_]+" symbols "${symbols}")
if(NOT symbols)
    message(FATAL_ERROR "No ALSA functions found, so this check does not work any more.")
endif()
# These only handle memory.
list(FILTER symbols EXCLUDE REGEX "^(snd_ctl_elem_(value|info)_([gs]et_[a-z_]+|clear)|snd_[a-z_]+_sizeof|snd_strerror)$")
if(symbols)
    message(FATAL_ERROR "From the real ALSA library, add them to the stand-in: ${symbols}")
endif()
