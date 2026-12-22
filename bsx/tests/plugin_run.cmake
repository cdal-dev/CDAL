# SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
# Runs bsx-plugin-run on test files that must fail and checks what it says about them.
# cmake -DRUN=<exe> -DDIR=<scratch> -DLIVE=<settings plugin> -DFAULTY=<crashing plugin>
#       -DEXITS=<plugin that ends the process> -DNEEDS_ID=<plugin that lists CDAL IDs> -P plugin_run.cmake
file(MAKE_DIRECTORY "${DIR}")
function(run name text code expected)
    file(WRITE "${DIR}/${name}.test" "${text}")
    execute_process(COMMAND "${RUN}" ${ARGN} "${DIR}/${name}.test" RESULT_VARIABLE result
        OUTPUT_VARIABLE out ERROR_VARIABLE out)
    if(NOT result STREQUAL "${code}")
        message(SEND_ERROR "${name}: exit code ${result}, not ${code}:\n${out}")
    endif()
    string(FIND "${out}" "${expected}" at)
    if(at EQUAL -1)
        message(SEND_ERROR "${name}: no \"${expected}\" in:\n${out}")
    endif()
endfunction()

# Mistakes in a test file are found before anything runs.
run(command "case a\nframe 3\n" 2 "command.test:2: there is no command frame" "${LIVE}")
run(event "case a\nsend HITS\n" 2 "event.test:2: there is no event HITS" "${LIVE}")
run(field "case a\nsend HIT target=3\n" 2 "HIT has the fields attacker_key, target_key" "${LIVE}")
run(key "case a\npress Ctrl+Nothing\n" 2 "no such key: Ctrl+Nothing" "${LIVE}")
run(quote "case a\nexpect log \"open\n" 2 "a \" is missing" "${LIVE}")
run(setup "case a\nframes 1\noff HIT\n" 2 "off goes at the start of a case" "${LIVE}")
run(no_case "frames 1\n" 2 "write \"case <name>\" before the first frames" "${LIVE}")

# A failed check names the line, and the other cases still run.
run(log "case a\nexpect log \"not there\"\ncase b\nframes 2\n" 1 "log.test:2: the log should have \"not there\"" "${LIVE}")
run(others "set Main/Lines=9\ncase a\nexpect log \"not there\"\ncase b\nframes 2\n" 1 "1 of 2 cases passed" "${LIVE}")
run(off "case a\noff HIT\nsend HIT\n" 1 "HIT is off in this case" "${LIVE}")
run(size "case a\nsend EQUIP tag=65536\n" 1 "tag can't hold 65536" "${LIVE}")
run(save "case a\nsave_game\n" 1 "write \"on CoSave\"" "${LIVE}")
run(setting "case a\nset Main/Lines=9\nchange Main/Lines=99\n" 1 "[Main] Lines can't be 99" "${LIVE}")
run(unknown "case a\nset Main/Lines=9\nchange Main/Nothing=1\n" 1 "describes no setting [Main] Nothing" "${LIVE}")

# Settings the way a player changes them.
run(change "case a\nset Main/Lines=9\nexpect setting Main/Lines=9\nchange Main/Lines=7\nexpect setting Main/Lines=7\nexpect setting Main/Corner=2\n" 0
    "1 of 1 cases passed" "${LIVE}")

# A plugin that lists CDAL IDs needs the game, or assume_ids.
run(needs "case a\nstart\n" 1 "did not load: needs CDAL" "${NEEDS_ID}")
run(expected "case a\nexpect state disabled \"needs CDAL\"\n" 0 "1 of 1 cases passed" "${NEEDS_ID}")
run(assumed "case a\nassume_ids\nexpect state loaded\n" 0 "1 of 1 cases passed" "${NEEDS_ID}")

# BSX switches off a plugin whose callback crashes and logs it as an error. The next case starts afresh.
run(crash "case a\nframes 3\ncase b\nexpect state loaded\n" 1 "an error in the log" "${FAULTY}")
run(after_crash "case a\nframes 3\ncase b\nexpect state loaded\n" 1 "ok    b" "${FAULTY}")

# A plugin that takes the whole process down is one failed case too.
run(exits "case a\nset Test/ExitDuringLoad=1\nstart\ncase b\nframes 1\n" 1 "the plugin ended the process" "${EXITS}")
run(where "case a\nset Test/ExitDuringLoad=1\nstart\n" 1
    "where.test:1: the plugin ended the process, code 86 while BSX loaded Interrupted" "${EXITS}")
run(after_exit "case a\nset Test/ExitDuringLoad=1\nstart\ncase b\nframes 1\n" 1 "ok    b" "${EXITS}")
