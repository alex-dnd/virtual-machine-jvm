# Egg

Egg — небольшой язык программирования со своим компилятором и виртуальной машиной. Это студенческий проект НИЯУ МИФИ на C++17.

Компилятор переводит исходник `.egg` в байткод `.boiled`, а виртуальная машина читает этот файл и выполняет инструкции. Достаточно один раз собрать инструмент `egg`, чтобы компилировать и запускать разные программы. Он также умеет показывать байткод в читаемом виде и записывать ход выполнения по инструкциям.

## Быстрый старт

Понадобятся CMake 3.20 или новее и компилятор с поддержкой C++17. Из корня репозитория можно собрать проект одной командой через [`just`](justfile).

```sh
just build
```

Та же сборка через CMake.

```sh
cmake -S . -B build
cmake --build build --parallel
```

При первой сборке CMake скачивает Catch2 с GitHub для тестов. После сборки запустите пример с факториалами.

```sh
./build/egg compile examples/factorial_sum.egg -o build/factorial_sum.boiled
./build/egg run build/factorial_sum.boiled
```

На экране появится `153` — сумма факториалов чисел от 1 до 5. В примере есть рекурсивная функция, цикл, вектор и класс со счётчиком. [Исходник программы](examples/factorial_sum.egg)

## Как выглядит Egg

Тип переменной указывается при объявлении. Например, `vector<int>` — список целых чисел. Эта программа копирует список и добавляет число в копию.

```egg
fn main() {
    vector<int> numbers = vector<int>[1, 2, 3];
    vector<int> copy = numbers;

    copy.push(4);

    println(numbers.size); // 3
    println(copy.size);    // 4
}
```

Сохраните пример в `example.egg`, затем выполните `./build/egg compile example.egg` и `./build/egg run example.boiled`.

В Egg есть целые числа, логические значения, ASCII-символы и текст, вложенные векторы, функции, классы, конструкторы и методы. Чтобы копирование объектов и векторов обходилось дешевле, виртуальная машина хранит общие данные в куче и отделяет их при записи. Поэтому в примере каждая переменная ведёт себя как независимый список.

## Заглянуть внутрь

`egg disasm` показывает байткод как текстовый ассемблер. Его можно отредактировать, собрать обратно командой `egg asm` и посмотреть ход выполнения с `--trace`.

```sh
./build/egg disasm build/factorial_sum.boiled > build/factorial_sum.asm
./build/egg asm build/factorial_sum.asm -o build/roundtrip.boiled
./build/egg run build/roundtrip.boiled --trace
```

Трассировка показывает вызовы функций, инструкции и верхние значения на стеке. Она печатается в отдельный поток, поэтому вывод самой программы можно по-прежнему перенаправить в файл. При ошибке исполнения, например при выходе за границы вектора, Egg указывает файл, строку и столбец.

## Тесты

`just test` собирает проект и запускает тесты. На GCC или Clang `just sanitize` запускает их с AddressSanitizer и UndefinedBehaviorSanitizer.

```sh
just test
just sanitize
```

Те же проверки доступны через CMake и CTest. Для санитайзеров добавьте `-DEGG_SANITIZE=ON` при конфигурации.

```sh
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Документация и участие

- [Примеры программ](examples/)
- [Спецификация Egg](docs/egg-spec-v0.1.md)
- [Инструкции ВМ](docs/bytecode-v0.1.md), [формат .boiled](docs/boiled-format-v1.md) и [текстовый ассемблер](docs/asm-format.md)
- [Значения, копирование и куча](docs/vm-values-and-heap.md) и [тест-план ВМ](docs/vm-test-plan.md)
- [Как внести изменения](CONTRIBUTING.md) и [доска задач](https://github.com/users/alex-dnd/projects/1)
