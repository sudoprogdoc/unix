#define _XOPEN_SOURCE 700          // включаем POSIX.1-2008 (нужно для nftw, FTW_PHYS и т.п.)
#define _DEFAULT_SOURCE            // включаем дополнительные расширения glibc (strdup и др.)

#include <stdio.h>                 // ввод/вывод: fprintf, perror, fopen, fread, fclose
#include <stdlib.h>                // malloc, realloc, free, qsort, exit
#include <string.h>                // strlen, strdup, memcmp, strerror
#include <errno.h>                 // errno — код ошибки последнего системного вызова
#include <sys/stat.h>              // struct stat, S_ISREG, stat
#include <sys/types.h>             // типы dev_t, ino_t, off_t
#include <unistd.h>                // unlink, link, getpid, close
#include <ftw.h>                   // nftw — обход дерева каталогов
#include <openssl/evp.h>           // EVP-интерфейс OpenSSL (SHA-1)

typedef struct {                   // структура описания одного файла
    char         *path;            // путь к файлу (строка, выделенная в куче)
    unsigned char hash[EVP_MAX_MD_SIZE]; // буфер под хэш (макс. размер для любого алгоритма EVP)
    unsigned int  hash_len;        // фактическая длина хэша в байтах
    off_t         size;            // размер файла в байтах
    dev_t         dev;             // идентификатор устройства (ФС), где лежит файл
    ino_t         ino;             // номер inode файла
} file_entry;                      // конец объявления структуры

static file_entry *g_files    = NULL; // глобальный массив записей о файлах
static size_t      g_nfiles   = 0;    // сколько записей уже добавлено
static size_t      g_capfiles = 0;    // текущая ёмкость массива g_files

static void add_file(const char *path, const struct stat *st) // добавляет файл в массив
{
    if (g_nfiles == g_capfiles) {  // если места нет — расширяем массив
        g_capfiles = g_capfiles ? g_capfiles * 2 : 64; // удваиваем ёмкость (или стартуем с 64)
        file_entry *tmp = realloc(g_files, g_capfiles * sizeof(*g_files)); // перевыделяем память
        if (!tmp) { perror("realloc"); exit(1); } // ошибка выделения — выходим
        g_files = tmp;             // сохраняем новый указатель
    }                              // конец блока расширения
    file_entry *e = &g_files[g_nfiles++]; // берём следующий слот и увеличиваем счётчик
    e->path = strdup(path);        // копируем путь в кучу
    if (!e->path) { perror("strdup"); exit(1); } // ошибка копирования — выходим
    e->size     = st->st_size;     // сохраняем размер файла
    e->dev      = st->st_dev;      // сохраняем устройство
    e->ino      = st->st_ino;      // сохраняем inode
    e->hash_len = 0;               // хэш пока не вычислен
}                                  // конец add_file

static int visit(const char *path, const struct stat *st, int flag, struct FTW *ftw) // колбэк для nftw
{
    (void)ftw;                     // параметр не используется — подавляем предупреждение
    if (flag == FTW_F && S_ISREG(st->st_mode)) // если это обычный файл
        add_file(path, st);        // добавляем его в список
    return 0;                      // 0 — продолжать обход
}                                  // конец visit

static int compute_sha1(const char *path, unsigned char *out, unsigned int *out_len) // считает SHA-1 файла
{
    FILE *f = fopen(path, "rb");   // открываем файл на чтение в бинарном режиме
    if (!f) return -1;             // не открылся — ошибка

    EVP_MD_CTX *ctx = EVP_MD_CTX_new(); // создаём контекст дайджеста
    if (!ctx) { fclose(f); return -1; } // нет контекста — закрываем файл и выходим

    int rc = -1;                   // код возврата: -1 — ошибка
    if (EVP_DigestInit_ex(ctx, EVP_sha1(), NULL) == 1) { // инициализируем SHA-1
        unsigned char buf[1 << 16]; // буфер чтения 64 КиБ
        size_t n;                  // сколько прочитано за раз
        rc = 0;                    // пока считаем, что всё ок
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) { // читаем блоками
            if (EVP_DigestUpdate(ctx, buf, n) != 1) { rc = -1; break; } // обновляем хэш; ошибка — выходим
        }                          // конец цикла чтения
        if (rc == 0 && ferror(f)) rc = -1; // была ошибка чтения — фиксируем
        if (rc == 0 && EVP_DigestFinal_ex(ctx, out, out_len) != 1) rc = -1; // завершаем и получаем хэш
    }                              // конец if инициализации
    EVP_MD_CTX_free(ctx);          // освобождаем контекст
    fclose(f);                     // закрываем файл
    return rc;                     // 0 — успех, -1 — ошибка
}                                  // конец compute_sha1

static int cmp_entries(const void *a, const void *b) // компаратор для qsort
{
    const file_entry *x = a, *y = b; // приводим указатели к нужному типу
    if (x->dev  != y->dev)  return (x->dev  < y->dev)  ? -1 : 1; // сначала по устройству
    if (x->size != y->size) return (x->size < y->size) ? -1 : 1; // затем по размеру
    if (x->hash_len != y->hash_len) // затем по длине хэша
        return (x->hash_len < y->hash_len) ? -1 : 1; // сравнение длин
    return memcmp(x->hash, y->hash, x->hash_len); // и наконец по содержимому хэша
}                                  // конец cmp_entries

static int replace_with_hardlink(const char *keep, const char *dup) // заменяет dup жёсткой ссылкой на keep
{
    size_t len = strlen(dup) + 32; // длина буфера под временное имя
    char *tmp = malloc(len);       // выделяем память под временное имя
    if (!tmp) return -1;           // не удалось — ошибка
    snprintf(tmp, len, "%s.dedup.%ld", dup, (long)getpid()); // формируем уникальное временное имя
    unlink(tmp);                   // на всякий случай удаляем старый временный файл

    int rc = -1, saved = 0;        // rc — результат; saved — сохранённый errno
    if (link(keep, tmp) == 0) {    // создаём жёсткую ссылку tmp -> keep
        if (rename(tmp, dup) == 0) { // атомарно подменяем dup на tmp
            rc = 0;                // успех
        } else {                   // rename не удался
            saved = errno;         // сохраняем errno
            unlink(tmp);           // удаляем временную ссылку
            errno = saved;         // восстанавливаем errno
        }                          // конец else
    }                              // конец if link
    free(tmp);                     // освобождаем буфер имени
    return rc;                     // 0 — успех, -1 — ошибка
}                                  // конец replace_with_hardlink

int main(int argc, char **argv)    // точка входа
{
    if (argc != 2) {               // ожидаем ровно один аргумент — каталог
        fprintf(stderr, "Usage: %s <directory>\n", argv[0]); // подсказка по использованию
        return 1;                  // ошибка аргументов
    }                              // конец проверки argc
    struct stat st;                // сюда получим информацию о каталоге
    if (stat(argv[1], &st) != 0 || !S_ISDIR(st.st_mode)) { // проверяем, что это каталог
        fprintf(stderr, "Not a directory: %s\n", argv[1]); // сообщение об ошибке
        return 1;                  // выходим с ошибкой
    }                              // конец проверки каталога

    if (nftw(argv[1], visit, 20, FTW_PHYS) != 0) // обходим дерево, не разыменовывая симлинки
        perror("nftw");            // если обход не удался — сообщаем

    fprintf(stderr, "Found %zu regular files\n", g_nfiles); // сколько файлов нашли

    for (size_t i = 0; i < g_nfiles; i++) { // для каждого найденного файла
        if (compute_sha1(g_files[i].path, g_files[i].hash, // считаем SHA-1
                         &g_files[i].hash_len) != 0) { // передаём указатель на длину
            fprintf(stderr, "hash failed: %s (%s)\n", // сообщение об ошибке хэширования
                    g_files[i].path, strerror(errno)); // путь и текст ошибки
            g_files[i].hash_len = 0; // помечаем, что хэша нет
        }                          // конец if ошибки
    }                              // конец цикла хэширования

    qsort(g_files, g_nfiles, sizeof(*g_files), cmp_entries); // сортируем: одинаковые файлы рядом

    size_t i = 0;                  // начало текущей группы
    while (i < g_nfiles) {         // идём по массиву группами
        size_t j = i + 1;          // ищем конец группы одинаковых файлов
        while (j < g_nfiles          // пока не конец массива
               && g_files[j].dev      == g_files[i].dev // то же устройство
               && g_files[j].size     == g_files[i].size // тот же размер
               && g_files[j].hash_len == g_files[i].hash_len // та же длина хэша
               && memcmp(g_files[j].hash, g_files[i].hash, // и тот же хэш
                         g_files[i].hash_len) == 0) // сравнение побайтовое
            j++;                   // расширяем группу

        if (j - i > 1 && g_files[i].hash_len > 0) { // группа из >1 файла и хэш валиден
            const char *keep = g_files[i].path; // первый файл — «эталон», его оставляем
            dev_t kdev = g_files[i].dev; // устройство эталона
            ino_t kino = g_files[i].ino; // inode эталона

            fprintf(stderr, "Duplicates (%zu): keep %s\n", j - i, keep); // лог: сколько дублей и кого оставляем
            for (size_t k = i + 1; k < j; k++) { // перебираем остальные файлы группы
                if (g_files[k].dev == kdev && g_files[k].ino == kino) { // это уже та же ссылка
                    fprintf(stderr, "  %s already linked\n", g_files[k].path); // сообщаем
                    continue;      // пропускаем
                }                  // конец проверки inode
                fprintf(stderr, "  -> link %s\n", g_files[k].path); // лог: что заменяем
                if (replace_with_hardlink(keep, g_files[k].path) != 0) // пробуем заменить
                    fprintf(stderr, "     FAILED: %s\n", strerror(errno)); // не удалось — лог
            }                      // конец цикла по дублям
        }                          // конец if группы
        i = j;                     // переходим к следующей группе
    }                              // конец while по массиву

    for (size_t k = 0; k < g_nfiles; k++) free(g_files[k].path); // освобождаем все пути
    free(g_files);                 // освобождаем массив
    return 0;                      // успешное завершение
}                                  // конец main