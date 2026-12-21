# UTPass

A Ubuntu Touch password management app aiming to be read-only compatible with [ZX2C4’s pass command line application](https://www.passwordstore.org/) the standard unix password manager.

## Installation

UTPass is avalaible on the [OpenStore](https://open-store.io)

[![OpenStore](https://open-store.io/badges/en_US.png)](https://open-store.io/app/utpass.qrouland)



## Export/Import

Assuming that there are already passwords in another device using [ZX2C4’s pass command line application](https://www.passwordstore.org/) and, therefore, that [gpg keys](https://gnupg.org/) have been previously generated for encryption purposes, these may be helpful commands:

Export gpg private keys in order to decrypt passwords:
```
gpg --output keys.gpg --export-secret-keys <key>
```

If your password store is hosted in a Git repository, you can clone it directly from the app using HTTP or SSH. For SSH, select **SSH KEY**, import the private and public key files and an OpenSSH `known_hosts` file containing the server's verified host key, then enter the repository URL (for example `git@example.com:store.git`). Verify the host key through a trusted independent channel before importing it. Each `known_hosts` entry holds one host and its public key, for example `example.com ssh-ed25519 AAAA...`; non-default ports require an entry like `[example.com]:2222 ssh-ed25519 AAAA...` and an `ssh://` URL, and hashed host names are supported. Importing a `known_hosts` file replaces the previously imported one. Connections to unknown hosts or hosts whose key has changed are refused. The app bundles libssh2 1.11 (OpenSSL backend), which supports current OpenSSH servers (`curve25519-sha256`, `rsa-sha2-256/512`, ECDSA and Ed25519 host keys) and OpenSSH-format RSA, ECDSA and Ed25519 private keys.

After cloning, use **Synchronize Password Store using Git** in settings to fetch updates. Synchronization uses the same method (HTTP, HTTP AUTH or SSH KEY) as the clone and only fast-forwards a clean working tree; local changes or divergent history are not overwritten. Enter the HTTP password or SSH key passphrase again when requested; it is not saved by the app. For SSH, host-key matching uses SHA-1 fingerprints, which have known collision-resistance limitations.

Otherwise, follow these steps to export it as a ZIP file for importing.

Export passwords to a ZIP archive, assuming they reside in the *.password-store* folder:
```
zip passwords.zip -r .password-store/
```

Files have the correct format for UTPass to import them and work as intended. It is highly recommended to remove them after imported to **UTPass**.


## Build & Tests

Initialize the library sources and build them before building the app. For an
arm64 device, run:

```sh
git submodule update --init --recursive
clickable build --libs libssh2 --arch arm64
clickable build --libs botan --arch arm64
clickable build --libs rnp --arch arm64
clickable build --arch arm64
```

Build Botan before RNP and use the same architecture for all commands.
For other targets, replace `arm64` with the target architecture. The app expects
the RNP headers and static libraries in the corresponding `build/<triplet>/rnp/install`
directory and libssh2 in `build/<triplet>/libssh2/install`; building the app alone
does not build these libraries. The libssh2 of the 20.04 SDK (1.8.0, libgcrypt
backend) cannot negotiate with current OpenSSH servers ("Unable to exchange
encryption keys"), so the newer one from `libs/libssh2` is bundled in its place.

See [Build & Tests wiki page](https://github.com/QRouland/UTPass/wiki/Build-&-Tests)

## Contributing & Translation

See [Contributing wiki page](https://github.com/QRouland/UTPass/wiki/Contributing)


## Useful Links

Some useful links related to UTPass development :
* [Ubports](https://ubports.com/) : Ubuntu Touch Community
* [ZX2C4’s pass command line application](https://www.passwordstore.org/) : The standard unix password manager.
* [Clickable](https://github.com/bhdouglass/clickable) : Compile, build, and deploy Ubuntu Touch click packages
* [Rnp](https://github.com/rnpgp/rnp) : High performance C++ OpenPGP library used by Mozilla Thunderbird 

## License

Copyright (C) 2007 Free Software Foundation, Inc. <https://fsf.org/>

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
