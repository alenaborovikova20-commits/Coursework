Сборка пакетов (только разработчик):
make release — собирает клиент, проверяет runtime-образ, выпускает DEB, Pacman и RPM.
make release-client — только компиляция и проверка клиента.
make package-deb / make package-arch / make package-rpm — упаковка готового клиента.
Для выпуска нужны Docker, dpkg-deb, zstd; RPM собирается через rpmbuild или Docker.
Сами установочные пакеты не содержат исходного проекта и не требуют make или компилятора.
