# The Linux image for scripts/ci/linux-docker.sh: Ubuntu 24.04 (CI's
# ubuntu-24.04 runner) with the compilers of CI's four Linux jobs
# (.github/workflows/ci.yml): GCC 14, and Clang 19 with its sanitizer
# runtimes.  Python and bash are for the script tests (tests/CMakeLists.txt);
# git is for the version (cmake/ArdopVersion.cmake); the German locale is
# for the numeric-locale test (tests/tnc_tests.cpp).
FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update -q \
    && apt-get install -y -q --no-install-recommends \
        ca-certificates git cmake make file binutils python3 \
        gcc-14 g++-14 clang-19 libclang-rt-19-dev locales \
    && locale-gen de_DE.UTF-8 \
    && rm -rf /var/lib/apt/lists/*
