FROM golang:1.25-bookworm AS build
RUN git clone --branch RELEASE.2025-10-15T17-29-55Z --depth 1 https://github.com/minio/minio.git /source
WORKDIR /source
RUN CGO_ENABLED=0 go build -trimpath -o /out/minio .
FROM debian:trixie-slim
COPY --from=golang:1.25-bookworm /etc/ssl/certs/ca-certificates.crt /etc/ssl/certs/ca-certificates.crt
RUN mkdir -p /usr/lib/ssl && ln -sf /etc/ssl/certs/ca-certificates.crt /usr/lib/ssl/cert.pem && sed -i -e s,http://deb.debian.org/debian-security,https://security.debian.org/debian-security,g -e s,http://deb.debian.org/debian,https://mirrors.kernel.org/debian,g /etc/apt/sources.list.d/debian.sources && apt-get update && apt-get install -y --no-install-recommends ca-certificates curl && rm -rf /var/lib/apt/lists/*
COPY --from=build /out/minio /usr/local/bin/minio
ENTRYPOINT ["minio"]
