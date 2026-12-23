# Компоненты FreeBSD

ApertumOS сохраняет собственное ядро, графическую оболочку, загрузчик и AFS3. Из FreeBSD release/14.3.0 перенесены strlcpy, strlcat и timingsafe_bcmp из lib/libc/string. Оригинальные файлы находятся в upstream/freebsd. Заголовки совместимости находятся в compat.

В этой ветке имя новой заметки формирует собственный код в explorer.h. strlcpy и strlcat остались только в тесте исходных компонентов test_bsd.c. timingsafe_bcmp применяется при сравнении производных ключей блокировки. Исходные уведомления ISC сохранены в файлах и THIRD-PARTY-NOTICES.txt. Последний включён также в ISO.

Источник https://github.com/freebsd/freebsd-src/tree/release/14.3.0/lib/libc/string

Драйверы и ядро FreeBSD требуют собственных интерфейсов ядра. В этой версии они не перенесены. Дальнейшие кандидаты требуют отдельной адаптации и испытаний.

Проверка функций на хосте выполняется командой cc -fno-builtin -Icompat test_bsd.c -o test-bsd && ./test-bsd.
