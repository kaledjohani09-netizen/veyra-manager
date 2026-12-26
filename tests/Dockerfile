FROM ubuntu:24.04@sha256:68ee22004a9109b44973313b02ff7b1de250f1de0f5ecb628d73f579aaff33ac
RUN apt-get update && apt-get install -y --no-install-recommends clang-18 libclang-rt-18-dev llvm-18 lld-18 libc6-dev g++ python3 python3-pil && rm -rf /var/lib/apt/lists/*
