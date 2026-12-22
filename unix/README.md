# ApertumOS Unix • 0.7.0.1 prev

Отдельная линия от исходников 0.7.7. В Git используется 0.7.0.1-prev. Сохраняет ядро ApertumOS, AFS3 и графические приложения. При запуске открывается терминал в /home/guest. F2 открывает файлы, F4 терминал, F5 параметры. F7 меняет раскладку.

```sh
uname
pwd
echo unix > a
echo two >> a
cat a | grep unix
wc -l a
ls / | grep home
cd /
cd ~
```

Команды echo, cat, grep, head, tail, wc, uname, pwd и ls используют последовательные текстовые конвейеры в памяти. grep ищет подстроку с учётом регистра. head и tail показывают десять строк. Поддерживаются > и >> в конце команды. Лимит результата 131071 байт. > заменяет содержимое. Нет POSIX ABI, fork/exec, разграничения пользователей, регулярных выражений и внешних Unix-программ. Папка /tmp обычная. Остальные команды ApertumOS доступны через help.

Для Linux нужны Python 3.12+, ziglang 0.15.2, Pillow, DejaVu Sans Mono, xorriso. Сборка через python3 build.py --setup. Проверка экрана через python3 test_unix.py с QEMU и OVMF.

Для Live используйте OVMF без Secure Boot, стандартный VGA, 2 ГиБ ОЗУ, PS/2, пункт 1 и Enter. Файлы временные. Установщик по I рассчитан на отдельный пустой IDE0 256 МиБ на i440fx. Не подключайте диски с данными.

## Восстановление исходников из корня ветки

Архив в artifacts содержит базу 0.7.4. Изменения до 0.7.0.1 prev находятся в preview.patch. Выполните в чистом каталоге репозитория на Linux

```bash
python3 artifacts/restore.py
unzip artifacts/ApertumOS-0.7.4-source.zip -d work
cd work
patch -p1 --binary < ../unix/preview.patch
python3 build.py --setup
```
