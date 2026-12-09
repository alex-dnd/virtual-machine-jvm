# ============================================================================
# egg_lexer — библиотека лексера и её тесты
# ============================================================================

cmake_minimum_required(VERSION 3.20)
project(egg LANGUAGES CXX)

# ----------------------------------------------------------------------------
# Базовые настройки языка
# ----------------------------------------------------------------------------

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ----------------------------------------------------------------------------
# Опции сборки
#
# EGG_WERROR — предупреждения превращаются в ошибки.
#   Нужно, чтобы CI не пропускал небрежный код.
#
# EGG_SANITIZE — включает AddressSanitizer и UndefinedBehaviorSanitizer.
#   Нужно для поиска выхода за границы массива и неопределённого поведения.
# ----------------------------------------------------------------------------

option(EGG_WERROR "Treat compiler warnings as errors" ON)
option(EGG_SANITIZE "Build with AddressSanitizer and UBSan" OFF)

# ----------------------------------------------------------------------------
# Библиотека egg_lexer
# ----------------------------------------------------------------------------

add_library(egg_lexer
  src/lexer/lexer.cpp
  src/lexer/scanner.cpp
  src/lexer/trivia.cpp
  src/lexer/tokens.cpp
  src/lexer/literals.cpp
)

# Заголовки из include/ доступны и самой библиотеке, и тем, кто её использует.
target_include_directories(egg_lexer PUBLIC include)

# ----------------------------------------------------------------------------
# Предупреждения компилятора
#
# Флаги разные для MSVC и GCC/Clang, поэтому они задаются отдельно.
# ----------------------------------------------------------------------------

if(MSVC)
  target_compile_options(egg_lexer PRIVATE
    /W4      # подробный уровень предупреждений
    /utf-8   # корректная работа с исходниками в UTF-8
  )

  if(EGG_WERROR)
    target_compile_options(egg_lexer PRIVATE /WX)
  endif()
else()
  target_compile_options(egg_lexer PRIVATE
    -Wall       # основные предупреждения
    -Wextra     # дополнительные предупреждения
    -Wpedantic  # предупреждения о нестандартных расширениях языка
  )

  if(EGG_WERROR)
    target_compile_options(egg_lexer PRIVATE -Werror)
  endif()
endif()

# ----------------------------------------------------------------------------
# Санитайзеры
#
# Включаются только по запросу: -DEGG_SANITIZE=ON.
# Флаги добавляются и при компиляции, и при линковке.
# ----------------------------------------------------------------------------

if(EGG_SANITIZE AND NOT MSVC)
  set(EGG_SANITIZER_FLAGS
    -fsanitize=address,undefined
    -fno-omit-frame-pointer
  )

  target_compile_options(egg_lexer PRIVATE ${EGG_SANITIZER_FLAGS})
  target_link_options(egg_lexer PUBLIC ${EGG_SANITIZER_FLAGS})
endif()


# ----------------------------------------------------------------------------
# egg_parser — инфраструктура синтаксического анализатора
# ----------------------------------------------------------------------------

add_library(egg_parser
  src/parser/parser.cpp
  src/parser/core.cpp
  src/parser/declarations.cpp
  src/parser/statements.cpp
  src/parser/expressions.cpp
)
target_include_directories(egg_parser PUBLIC include)
target_link_libraries(egg_parser PUBLIC egg_lexer)

if(MSVC)
  target_compile_options(egg_parser PRIVATE /W4 /utf-8)
  if(EGG_WERROR)
    target_compile_options(egg_parser PRIVATE /WX)
  endif()
else()
  target_compile_options(egg_parser PRIVATE -Wall -Wextra -Wpedantic)
  if(EGG_WERROR)
    target_compile_options(egg_parser PRIVATE -Werror)
  endif()
endif()

if(EGG_SANITIZE AND NOT MSVC)
  target_compile_options(egg_parser PRIVATE ${EGG_SANITIZER_FLAGS})
  target_link_options(egg_parser PUBLIC ${EGG_SANITIZER_FLAGS})
endif()

# ----------------------------------------------------------------------------
# Тесты. Тесты собираются только если включена поддержка CTest
# ----------------------------------------------------------------------------

include(CTest)

if(BUILD_TESTING)
  # Catch2 подключается автоматически через FetchContent.
  # GIT_SHALLOW уменьшает объём загрузки: клонируется только нужный коммит.
  include(FetchContent)

  FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.16.1
    GIT_SHALLOW    TRUE
  )

  FetchContent_MakeAvailable(Catch2)

  # Исполняемый файл со всеми модульными тестами.
  add_executable(lexer_tests
    tests/test_trivia.cpp    # Нина
    tests/test_words.cpp     # Дима Петрик
    tests/test_literals.cpp  # Леша
    tests/test_spec.cpp      # Дима Цой
  )

  # egg_lexer — тестируемая библиотека.
  # Catch2::Catch2WithMain предоставляет main() для тестового исполняемого файла.
  target_link_libraries(lexer_tests PRIVATE
    egg_lexer
    Catch2::Catch2WithMain
  )

  if(MSVC)
    target_compile_options(lexer_tests PRIVATE /utf-8)
  endif()

  # Регистрирует каждый TEST_CASE из Catch2 как отдельный тест в CTest.
  list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
  include(Catch)
  catch_discover_tests(lexer_tests)
endif()


if(BUILD_TESTING)
  add_executable(parser_tests
    tests/test_parser_core.cpp
    tests/test_parser_declarations.cpp
    tests/test_parser_statements.cpp
    tests/test_parser_expressions.cpp
    tests/test_parser_spec.cpp
  )
  target_link_libraries(parser_tests PRIVATE
    egg_parser
    egg_lexer
    Catch2::Catch2WithMain
  )
  if(MSVC)
    target_compile_options(parser_tests PRIVATE /utf-8)
  endif()
  catch_discover_tests(parser_tests)
endif()

# Статическая семантика использует AST из публичных заголовков.
add_library(egg_semantic
  src/semantic/calls.cpp
  src/semantic/declarations.cpp
  src/semantic/scopes.cpp
  src/semantic/expressions.cpp
  src/semantic/statements.cpp
)
target_include_directories(egg_semantic PUBLIC include)
if(MSVC)
  target_compile_options(egg_semantic PRIVATE /W4 /utf-8)
  if(EGG_WERROR)
    target_compile_options(egg_semantic PRIVATE /WX)
  endif()
else()
  target_compile_options(egg_semantic PRIVATE -Wall -Wextra -Wpedantic)
  if(EGG_WERROR)
    target_compile_options(egg_semantic PRIVATE -Werror)
  endif()
  if(EGG_SANITIZE)
    target_compile_options(egg_semantic PRIVATE ${EGG_SANITIZER_FLAGS})
    target_link_options(egg_semantic PUBLIC ${EGG_SANITIZER_FLAGS})
  endif()
endif()

# Общий исполняемый файл семантических тестов (S1).
# Остальные участники добавляют сюда свои tests/test_semantic_*.cpp при слиянии.
if(BUILD_TESTING)
  add_executable(semantic_tests
    tests/test_semantic_declarations.cpp
    tests/test_semantic_scopes.cpp
    tests/test_semantic_expressions.cpp
    tests/test_semantic_statements.cpp
    tests/test_semantic_spec.cpp
  )
  target_link_libraries(semantic_tests PRIVATE
    egg_semantic
    egg_parser
    egg_lexer
    Catch2::Catch2WithMain
  )
  if(MSVC)
    target_compile_options(semantic_tests PRIVATE /utf-8)
  endif()
  catch_discover_tests(semantic_tests)
endif()

add_library(egg_bytecode
  src/bytecode/compiler.cpp
  src/bytecode/expressions.cpp
  src/bytecode/reader.cpp
  src/bytecode/statements.cpp
  src/bytecode/validation.cpp
  src/bytecode/writer.cpp
)
target_include_directories(egg_bytecode PUBLIC include)
target_link_libraries(egg_bytecode PRIVATE egg_parser egg_semantic)

add_library(egg_vm
  src/vm/arithmetic.cpp
  src/vm/io.cpp
  src/vm/machine.cpp
)
target_link_libraries(egg_vm PUBLIC egg_bytecode)

add_executable(egg src/main.cpp)
target_link_libraries(egg PRIVATE egg_bytecode egg_vm)

foreach(target egg_bytecode egg_vm egg)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /utf-8)
    if(EGG_WERROR)
      target_compile_options(${target} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    if(EGG_WERROR)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
    if(EGG_SANITIZE)
      target_compile_options(${target} PRIVATE ${EGG_SANITIZER_FLAGS})
      target_link_options(${target} PRIVATE ${EGG_SANITIZER_FLAGS})
    endif()
  endif()
endforeach()

if(BUILD_TESTING)
  add_executable(bytecode_tests tests/test_bytecode.cpp tests/test_bytecode_reader.cpp)
  target_link_libraries(bytecode_tests PRIVATE egg_bytecode Catch2::Catch2WithMain)
  catch_discover_tests(bytecode_tests)

  add_executable(vm_tests tests/test_vm.cpp tests/test_vm_vectors.cpp tests/test_vm_objects.cpp)
  target_link_libraries(vm_tests PRIVATE egg_vm Catch2::Catch2WithMain)
  catch_discover_tests(vm_tests)

  # Демонстрационный тест кучи (7.2) подключается, когда появляется src/vm/heap.h.
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/vm/heap.h")
    add_executable(heap_tests tests/test_heap.cpp)
    target_include_directories(heap_tests PRIVATE src/vm)
    target_link_libraries(heap_tests PRIVATE egg_vm Catch2::Catch2WithMain)
    catch_discover_tests(heap_tests)
  endif()

  # Сквозные тесты CLI: egg compile -> egg run. DISABLED снимается, когда ВМ
  # начинает исполнять нужные инструкции (см. docs/vm-test-plan.md).
  # Необязательный четвёртый аргумент — файл, подаваемый на stdin.
  function(egg_cli_test name source expected)
    set(input)
    if(ARGC GREATER 3)
      set(input -DINPUT_FILE=${ARGV3})
    endif()
    add_test(NAME ${name}
             COMMAND ${CMAKE_COMMAND} -DEGG=$<TARGET_FILE:egg> -DSOURCE=${source}
                     -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${name}.boiled
                     "-DEXPECTED=${expected}" ${input}
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli/egg_run.cmake)
  endfunction()

  egg_cli_test(cli_vm_basics ${CMAKE_CURRENT_SOURCE_DIR}/examples/vm_basics.egg "15\n120\n"
               ${CMAKE_CURRENT_SOURCE_DIR}/tests/programs/vm_basics.input)

  egg_cli_test(cli_factorial_sum_recompile ${CMAKE_CURRENT_SOURCE_DIR}/examples/factorial_sum.egg
               "153\n")
  add_test(NAME cli_factorial_sum_boiled
           COMMAND ${CMAKE_COMMAND} -DEGG=$<TARGET_FILE:egg>
                   -DBOILED=${CMAKE_CURRENT_SOURCE_DIR}/examples/factorial_sum.boiled
                   "-DEXPECTED=153\n" -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli/egg_run.cmake)
  set_tests_properties(cli_factorial_sum_recompile cli_factorial_sum_boiled
                       PROPERTIES DISABLED TRUE) # снять после итерации 8

  egg_cli_test(cli_nested_copy ${CMAKE_CURRENT_SOURCE_DIR}/tests/programs/nested_copy.egg "2\n3\n")
  set_tests_properties(cli_nested_copy PROPERTIES DISABLED TRUE) # снять после итерации 7
endif()
