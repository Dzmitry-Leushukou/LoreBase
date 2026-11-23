FROM debian:trixie-slim AS toolchain
COPY --from=golang:1.25-bookworm /etc/ssl/certs/ca-certificates.crt /etc/ssl/certs/ca-certificates.crt
RUN mkdir -p /usr/lib/ssl && ln -sf /etc/ssl/certs/ca-certificates.crt /usr/lib/ssl/cert.pem && sed -i -e s,http://deb.debian.org/debian-security,https://security.debian.org/debian-security,g -e s,http://deb.debian.org/debian,https://mirrors.kernel.org/debian,g /etc/apt/sources.list.d/debian.sources && apt-get update && apt-get install -y --no-install-recommends ca-certificates git cmake ninja-build g++ libjsoncpp-dev libssl-dev uuid-dev zlib1g-dev libpq-dev libhiredis-dev librabbitmq-dev libargon2-dev curl && rm -rf /var/lib/apt/lists/*
RUN git clone --branch v1.9.14 --depth 1 --recurse-submodules --shallow-submodules https://github.com/drogonframework/drogon.git /tmp/drogon && cmake -S /tmp/drogon -B /tmp/drogon/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_EXAMPLES=OFF -DBUILD_CTL=OFF -DBUILD_TESTING=OFF -DBUILD_POSTGRESQL=ON -DBUILD_MYSQL=OFF -DBUILD_SQLITE=OFF -DBUILD_REDIS=ON -DLIBPQ_BATCH_MODE=OFF && cmake --build /tmp/drogon/build -j 4 && cmake --install /tmp/drogon/build && rm -rf /tmp/drogon
RUN apt-get update && apt-get install -y --no-install-recommends libcurl4-openssl-dev libicu-dev && rm -rf /var/lib/apt/lists/*
FROM toolchain AS build
WORKDIR /source
COPY CMakeLists.txt ./
COPY shared shared
COPY gateway gateway
COPY user-service user-service
COPY article-service article-service
COPY comment-service comment-service
COPY report-service report-service
COPY notification-service notification-service
COPY tests tests
RUN cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /build -j 2
FROM debian:trixie-slim
COPY --from=golang:1.25-bookworm /etc/ssl/certs/ca-certificates.crt /etc/ssl/certs/ca-certificates.crt
RUN mkdir -p /usr/lib/ssl && ln -sf /etc/ssl/certs/ca-certificates.crt /usr/lib/ssl/cert.pem && sed -i -e s,http://deb.debian.org/debian-security,https://security.debian.org/debian-security,g -e s,http://deb.debian.org/debian,https://mirrors.kernel.org/debian,g /etc/apt/sources.list.d/debian.sources && apt-get update && apt-get install -y --no-install-recommends libjsoncpp26 libssl3t64 libuuid1 zlib1g libpq5 libhiredis1.1.0 librabbitmq4 libargon2-1 libicu76 curl ca-certificates && rm -rf /var/lib/apt/lists/*
COPY --from=build /usr/local/lib /usr/local/lib
RUN ldconfig
COPY --from=build /build/gateway /build/user-service /build/article-service /build/comment-service /build/report-service /build/notification-service /build/event_tests /build/user_tests /build/gateway_fixture /build/article_tests /build/notification_fixture /app/bin/
COPY --from=build /build/CTestTestfile.cmake /app/tests/
COPY gateway/migrations /app/migrations/gateway
COPY user-service/migrations /app/migrations/user-service
COPY article-service/migrations /app/migrations/article-service
COPY comment-service/migrations /app/migrations/comment-service
COPY report-service/migrations /app/migrations/report-service
COPY notification-service/migrations /app/migrations/notification-service
RUN useradd --system --uid 10001 app
USER app
WORKDIR /app
CMD ["sh", "-c", "exec /app/bin/$SERVICE_NAME"]
