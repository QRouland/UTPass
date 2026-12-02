### SSH host trust

`Git.knownHosts` is the path of the application's imported trust file.
`Git.importKnownHosts(sourceUrl)` atomically replaces it with a local file and
returns whether the import succeeded. Verify host keys through an independent,
trusted channel before importing; importing a file trusts its entries.

Use OpenSSH `known_hosts` format supported by libssh2, one host and public key
per entry, for example `example.com ssh-rsa AAAA...` or
`[example.com]:2222 ssh-rsa AAAA...`. Hashed hostnames supported by libssh2
may also be used. Unknown hosts, changed keys, missing files and unsupported
key data are rejected. Older libgit2 exposes a SHA-1 host-key fingerprint;
matching therefore uses that fingerprint against the imported key bytes.