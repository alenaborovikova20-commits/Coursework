Name: antifraud-coursework
Version: 1.3.9
Release: 1
Summary: Antifraud transaction journal
License: LicenseRef-Unspecified
Source0: %{name}-%{version}.tar.gz
ExclusiveArch: x86_64
AutoReqProv: no
Requires: bash, coreutils, util-linux, openssl, gnupg2, zenity, xorg-x11-xauth, sed
Requires: (docker-ce or moby-engine)
Requires: (docker-compose-plugin >= 2.20 or docker-compose >= 2.20)

%description
Financial transaction registration, risk analysis and encrypted backups.
The Qt client and PostgreSQL are launched in Docker.

%prep
%build

%install
mkdir -p %{buildroot}
tar -xzf %{SOURCE0} -C %{buildroot}

%files
%defattr(-,root,root,-)
/opt/antifraud
/usr/bin/antifraud
/usr/share/applications/antifraud.desktop
