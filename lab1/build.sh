#!/bin/sh

# Коды завершения:
# 0 — успешная сборка
# 1 — ошибка использования
# 2 — не найден Output
# 3 — неизвестный тип файла
# 4 — ошибка создания временного каталога
# 5 — ошибка компиляции
# 6 — ошибка перемещения результата

if [ "$#" -ne 1 ]; then
    echo "Usage: $0 <source-file>" >&2
    exit 1
fi

src=$1

if [ ! -f "$src" ]; then
    echo "Error: source file does not exist: $src" >&2
    exit 1
fi

case "$src" in
    /*) ;;
    *) src=$(pwd)/$src ;;
esac

src_dir=$(dirname "$src")
src_name=$(basename "$src")

case "$src_name" in
    *.c) type=c ;;
    *.cpp|*.cc|*.cxx) type=cpp ;;
    *.tex) type=tex ;;
    *)
        echo "Error: unsupported source file type" >&2
        exit 3
        ;;
esac

output=$(sed -n \
    's/.*Output:[[:space:]]*\([^[:space:]]*\).*/\1/p' "$src" | sed -n '1p')

if [ -z "$output" ]; then
    echo "Error: Output directive not found" >&2
    exit 2
fi

case "$output" in
    */*|.|..)
        echo "Error: Output must be a filename, not a path" >&2
        exit 2
        ;;
esac

tmp=$(mktemp -d "${TMPDIR:-/tmp}/build.XXXXXX") || {
    echo "Error: cannot create temporary directory" >&2
    exit 4
}

cleanup()
{
    rm -rf "$tmp"
}

trap cleanup 0
trap 'exit 128' HUP INT TERM

cp "$src" "$tmp/$src_name" || exit 5

cd "$tmp" || exit 5

case "$type" in
    c)
        cc "$src_name" -o "$output"
        ;;
    cpp)
        c++ "$src_name" -o "$output"
        ;;
    tex)
        pdflatex -interaction=nonstopmode -halt-on-error "$src_name"
        ;;
esac

status=$?

if [ "$status" -ne 0 ]; then
    echo "Error: compilation failed (exit code $status)" >&2
    exit 5
fi

if [ ! -f "$tmp/$output" ]; then
    echo "Error: output file was not generated" >&2
    exit 5
fi

if ! mv "$tmp/$output" "$src_dir/$output"; then
    echo "Error: cannot move output file" >&2
    exit 6
fi

echo "Build successful: $src_dir/$output"

exit 0