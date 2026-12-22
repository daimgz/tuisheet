# patches

Each new feature is distributed as a diff against this version of the tree.

There are no runtime toggles: to enable a patch, apply it and rebuild.

```sh
patch -p1 < patches/name.patch
make clean all
```

No patches are applied at the moment; Normal/Insert/Visual modes are already in the core.
