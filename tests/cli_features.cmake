file(REMOVE "${WORK}/feature-output.csv")
file(WRITE "${WORK}/feature-input.txt" "TKT-123456\nTKT-654321\nnot a ticket\n")
set(presets "${SOURCE}/regex-user-presets.ini")
execute_process(COMMAND "${CLI}" --file "${WORK}/feature-input.txt" --preset email,emial
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 2 OR NOT err MATCHES "emial")
  message(FATAL_ERROR "Unknown preset ID must fail with its name: ${rc} ${err}")
endif()
execute_process(COMMAND "${CLI}" --file "${WORK}/feature-input.txt" --file "${WORK}/missing.bin"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 2 OR NOT err MATCHES "missing.bin")
  message(FATAL_ERROR "Missing input beside a valid input must fail: ${rc} ${err}")
endif()
execute_process(COMMAND "${CLI}" --file "${WORK}/feature-input.txt" --min-size -1
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 2 OR NOT err MATCHES "invalid number")
  message(FATAL_ERROR "Negative size must fail: ${rc} ${err}")
endif()
execute_process(COMMAND "${CLI}" --file "${WORK}/feature-input.txt" --regex TKT --preset email
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 2 OR NOT err MATCHES "cannot be combined")
  message(FATAL_ERROR "Regex and preset together must fail: ${rc} ${err}")
endif()
execute_process(COMMAND "${CLI}" --file "${WORK}/feature-input.txt" --scheme HTTTP
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 2 OR NOT err MATCHES "HTTTP|htttp")
  message(FATAL_ERROR "Unknown scheme must fail: ${rc} ${err}")
endif()
execute_process(COMMAND "${CLI}" --list-user-presets --presets-file "${presets}"
  RESULT_VARIABLE rc OUTPUT_VARIABLE names ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT names MATCHES "Support ticket IDs" OR NOT names MATCHES "Semantic versions")
  message(FATAL_ERROR "Preset listing failed: ${rc} ${err} ${names}")
endif()
execute_process(COMMAND "${CLI}" --file "${WORK}/feature-input.txt"
  --user-preset "Support ticket IDs" --presets-file "${presets}" --format json
  RESULT_VARIABLE rc OUTPUT_VARIABLE output ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "Preset scan failed: ${rc} ${err}")
endif()
string(JSON count LENGTH "${output}")
string(JSON group GET "${output}" 0 group)
if(NOT count EQUAL 2 OR NOT group STREQUAL "Support ticket IDs")
  message(FATAL_ERROR "Bad JSON result: ${output}")
endif()
execute_process(COMMAND "${CLI}" --regex "no-match"
  --user-preset "Support ticket IDs" --presets-file "${presets}"
  --file "${WORK}/feature-input.txt" --format json
  RESULT_VARIABLE rc OUTPUT_VARIABLE output)
string(JSON count LENGTH "${output}")
if(NOT rc EQUAL 1 OR NOT count EQUAL 0)
  message(FATAL_ERROR "Explicit options must override the user preset regardless of argument order")
endif()
execute_process(COMMAND "${CLI}" --presets-file "${presets}" --user-preset "missing"
  --file "${WORK}/feature-input.txt" RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 2)
  message(FATAL_ERROR "Unknown preset must fail")
endif()
execute_process(COMMAND "${CLI}" --format yaml --file "${WORK}/feature-input.txt"
  RESULT_VARIABLE rc ERROR_VARIABLE err)
if(NOT rc EQUAL 2)
  message(FATAL_ERROR "Unknown export format must fail")
endif()
execute_process(COMMAND "${CLI}" --file "${WORK}/feature-input.txt"
  --user-preset "Support ticket IDs" --presets-file "${presets}"
  --format csv --out "${WORK}/feature-output.csv"
  RESULT_VARIABLE rc OUTPUT_VARIABLE output ERROR_VARIABLE err)
file(READ "${WORK}/feature-output.csv" csv)
if(NOT rc EQUAL 0 OR NOT csv MATCHES "group,value,encoding,source" OR NOT csv MATCHES "TKT-123456")
  message(FATAL_ERROR "CSV export failed: ${err}")
endif()
execute_process(COMMAND "${CLI}" --file "${WORK}/feature-input.txt"
  --user-preset "Support ticket IDs" --presets-file "${presets}" --format csv
  RESULT_VARIABLE rc OUTPUT_FILE "${WORK}/feature-stdout.csv" ERROR_VARIABLE err)
file(SHA256 "${WORK}/feature-stdout.csv" consoleHash)
file(SHA256 "${WORK}/feature-output.csv" fileHash)
if(NOT rc EQUAL 0 OR NOT consoleHash STREQUAL fileHash)
  message(FATAL_ERROR "Console and --out CSV differ: ${err}")
endif()
file(REMOVE "${WORK}/feature-sessions.sqlite")
execute_process(COMMAND "${CLI}" --file "${WORK}/feature-input.txt"
  --user-preset "Support ticket IDs" --presets-file "${presets}"
  --save-job "Tickets" --save-session "First" --db "${WORK}/feature-sessions.sqlite"
  RESULT_VARIABLE rc OUTPUT_VARIABLE saved ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT err MATCHES "session 1")
  message(FATAL_ERROR "Session/job save failed: ${rc} ${err} ${saved}")
endif()
execute_process(COMMAND "${CLI}" --list-jobs --db "${WORK}/feature-sessions.sqlite"
  RESULT_VARIABLE rc OUTPUT_VARIABLE jobs)
if(NOT rc EQUAL 0 OR NOT jobs MATCHES "Tickets")
  message(FATAL_ERROR "Job listing failed: ${jobs}")
endif()
execute_process(COMMAND "${CLI}" --run-job "Tickets" --db "${WORK}/feature-sessions.sqlite"
  --save-session "Second" RESULT_VARIABLE rc OUTPUT_VARIABLE rerun ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT err MATCHES "session 2")
  message(FATAL_ERROR "Job run failed: ${rc} ${err} ${rerun}")
endif()
execute_process(COMMAND "${CLI}" --open-session 1 --db "${WORK}/feature-sessions.sqlite"
  RESULT_VARIABLE rc OUTPUT_VARIABLE opened)
if(NOT rc EQUAL 0 OR NOT opened MATCHES "TKT-123456")
  message(FATAL_ERROR "Session reopen failed: ${opened}")
endif()
execute_process(COMMAND "${CLI}" --compare-sessions 1 2 --db "${WORK}/feature-sessions.sqlite"
  RESULT_VARIABLE rc OUTPUT_VARIABLE compared)
if(NOT rc EQUAL 0 OR NOT compared MATCHES "Added:" OR NOT compared MATCHES "Removed:")
  message(FATAL_ERROR "Session compare failed: ${compared}")
endif()
execute_process(COMMAND "${CLI}" --file "${WORK}/feature-input.txt"
  --user-preset "Support ticket IDs" --user-preset "Semantic versions"
  --presets-file "${presets}" --format json
  RESULT_VARIABLE rc OUTPUT_VARIABLE combined ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT combined MATCHES "Support ticket IDs")
  message(FATAL_ERROR "Combined profile failed: ${rc} ${err}")
endif()

file(WRITE "${WORK}/escaped-input.txt" "cfg={\"u\":\"https:\\/\\/cdn.example.com\\/app.zip\"}\nplain https://keep.example.org/x\n")
execute_process(COMMAND "${CLI}" --file "${WORK}/escaped-input.txt" --scheme HTTPS --format json
  RESULT_VARIABLE rc OUTPUT_VARIABLE schemeOutput ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT schemeOutput MATCHES "keep.example.org")
  message(FATAL_ERROR "Uppercase scheme must match: ${rc} ${err}")
endif()
execute_process(COMMAND "${CLI}" --file "${WORK}/escaped-input.txt" --format json
  RESULT_VARIABLE rc OUTPUT_VARIABLE output ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT output MATCHES "https://cdn.example.com/app.zip" OR NOT output MATCHES "\"Escaped\"")
  message(FATAL_ERROR "JSON-escaped URL not found by the CLI: ${rc} ${err} ${output}")
endif()
execute_process(COMMAND "${CLI}" --no-escaped --file "${WORK}/escaped-input.txt" --format json
  RESULT_VARIABLE rc OUTPUT_VARIABLE output)
if(output MATCHES "cdn.example.com")
  message(FATAL_ERROR "--no-escaped must turn the escaped decoder off")
endif()
execute_process(COMMAND "${CLI}" --ignore example.com --file "${WORK}/escaped-input.txt" --format json
  RESULT_VARIABLE rc OUTPUT_VARIABLE output)
if(output MATCHES "cdn.example.com" OR NOT output MATCHES "keep.example.org")
  message(FATAL_ERROR "--ignore example.com must hide cdn.example.com but keep keep.example.org: ${output}")
endif()

file(WRITE "${WORK}/download-input.txt" "x https://dl.rippertest.net/plugins/Synth5/Synth_5_10_8.zip y\n\"/plugins/Synth5/Synth_5_10_9.zip\"\n")
execute_process(COMMAND "${CLI}" --file "${WORK}/download-input.txt" --preset fileurl
  RESULT_VARIABLE rc OUTPUT_VARIABLE output ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT output MATCHES "https://dl.rippertest.net/plugins/Synth5/Synth_5_10_9.zip")
  message(FATAL_ERROR "Partial download path did not get its host: ${rc} ${err} ${output}")
endif()
file(WRITE "${WORK}/accent-input.txt" "x https://cdn.example.com/files/1.0.0/ufs/Base.rar y\n\"/files/1.0.0/ufs/Pulsación.rar\"\nz https://cdn.example.com/files/1.0.0/ufs/Pulsación.rar\n")
execute_process(COMMAND "${CLI}" --file "${WORK}/accent-input.txt" --preset fileurl
  ENCODING UTF-8 RESULT_VARIABLE rc OUTPUT_VARIABLE output ERROR_VARIABLE err)
string(REGEX MATCHALL "https://cdn.example.com/files/1.0.0/ufs/Pulsación.rar" full "${output}")
list(LENGTH full count)
if(NOT rc EQUAL 0 OR NOT count EQUAL 2)
  message(FATAL_ERROR "Accented download path lost letters or its host: ${rc} ${err} ${output}")
endif()
execute_process(COMMAND "${CLI}" --file "${WORK}/accent-input.txt"
  ENCODING UTF-8 RESULT_VARIABLE rc OUTPUT_VARIABLE output ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT output MATCHES "https://cdn.example.com/files/1.0.0/ufs/Pulsación.rar")
  message(FATAL_ERROR "Accented URL cut in URL mode: ${rc} ${err} ${output}")
endif()
execute_process(COMMAND "${CLI}" --threads 1 --file "${WORK}/accent-input.txt"
  ENCODING UTF-8 RESULT_VARIABLE rc OUTPUT_VARIABLE one ERROR_VARIABLE err)
if(NOT rc EQUAL 0 OR NOT one STREQUAL output)
  message(FATAL_ERROR "--threads 1 must give the same output: ${rc} ${err} ${one}")
endif()
foreach(bad 0 65 x)
  execute_process(COMMAND "${CLI}" --threads ${bad} --file "${WORK}/accent-input.txt"
    RESULT_VARIABLE rc OUTPUT_QUIET ERROR_QUIET)
  if(NOT rc EQUAL 2)
    message(FATAL_ERROR "--threads ${bad} must be refused, got ${rc}")
  endif()
endforeach()
