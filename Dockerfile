FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends build-essential cmake qt6-base-dev qt6-qpa-plugins libpq-dev fonts-dejavu-core libxcb-cursor0 libssl-dev libgl1 libxkbcommon-x11-0 && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY CMakeLists.txt .
COPY src src
COPY sql sql
COPY tests tests
RUN cmake -S . -B build && cmake --build build -j2
ENV SQL_DIR=/app/sql QT_QPA_PLATFORM=xcb
CMD ["/app/build/antifraud_system"]
