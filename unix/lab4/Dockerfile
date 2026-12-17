FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev librabbitmq-dev
WORKDIR /src
COPY *.c *.h ./
RUN gcc -O2 -Wall -Wextra -o manager manager.c common.c -lrabbitmq \
 && gcc -O2 -Wall -Wextra -o worker  worker.c  common.c -lrabbitmq

FROM debian:bookworm-slim AS base
RUN apt-get update && apt-get install -y --no-install-recommends librabbitmq4 \
 && rm -rf /var/lib/apt/lists/*
USER nobody

FROM base AS manager
COPY --from=build /src/manager /usr/local/bin/
CMD ["manager"]

FROM base AS worker
COPY --from=build /src/worker /usr/local/bin/
CMD ["worker"]
