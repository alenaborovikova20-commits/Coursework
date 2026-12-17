FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends libqt6widgets6t64 qt6-translations-l10n qt6-qpa-plugins libpq5 libssl3t64 fonts-dejavu-core libxcb-cursor0 libgl1 libxkbcommon-x11-0 && rm -rf /var/lib/apt/lists/*
WORKDIR /app
COPY antifraud_system /app/antifraud_system
ENV QT_QPA_PLATFORM=xcb
CMD ["/app/antifraud_system"]
