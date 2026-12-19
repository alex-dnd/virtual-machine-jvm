# Сквозной запуск CLI: [egg compile SOURCE -o OUTPUT] -> egg run BOILED, сравнение stdout.
# Параметры: EGG, EXPECTED, а также либо SOURCE и OUTPUT, либо BOILED; INPUT_FILE — stdin.
set(input_option)
if(DEFINED INPUT_FILE)
  set(input_option INPUT_FILE "${INPUT_FILE}")
endif()
if(DEFINED SOURCE)
  execute_process(COMMAND "${EGG}" compile "${SOURCE}" -o "${OUTPUT}"
                  RESULT_VARIABLE compile_status ERROR_VARIABLE compile_error)
  if(NOT compile_status EQUAL 0)
    message(FATAL_ERROR "egg compile failed (${compile_status}): ${compile_error}")
  endif()
  set(BOILED "${OUTPUT}")
endif()
execute_process(COMMAND "${EGG}" run "${BOILED}" ${input_option}
                RESULT_VARIABLE run_status OUTPUT_VARIABLE run_output ERROR_VARIABLE run_error)
if(NOT run_status EQUAL 0)
  message(FATAL_ERROR "egg run failed (${run_status}): ${run_error}")
endif()
if(NOT run_output STREQUAL "${EXPECTED}")
  message(FATAL_ERROR "unexpected output:\n${run_output}\nexpected:\n${EXPECTED}")
endif()
