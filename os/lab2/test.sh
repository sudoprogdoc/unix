#!/usr/bin/env bash

mkfifo /tmp/testfifo 2>/dev/null
( sleep 3; echo "hello"; sleep 1; echo "world"; sleep 2 ) > /tmp/testfifo &
NC_PID=$!
nc 127.0.0.1 3000 < /tmp/testfifo &
CLIENT_PID=$!
sleep 0.5


echo "второе соединение"
timeout 1 nc 127.0.0.1 3000 && echo "ОШИБКА: второе соединение не закрылось" || echo "OK: второе соединение закрыто"

echo "SIGHUP"
kill -HUP $(pgrep -f './main' | head -1)

wait $NC_PID 2>/dev/null
wait $CLIENT_PID 2>/dev/null
rm -f /tmp/testfifo