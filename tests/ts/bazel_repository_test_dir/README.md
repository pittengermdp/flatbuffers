This directory is not intended to be used independently of the flatbuffers
repository. Instead, this whole directory serves as a unit test for the
`rules_js` integration in the flatbuffers repo.

It is a separate Bazel module that depends on the repository around it, so run
it from this directory, on x86-64 Linux.
```console
$ bazel test //...
```
