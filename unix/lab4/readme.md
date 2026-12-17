docker compose up --build -d
docker compose up -d --scale worker=6

curl -X POST "http://localhost:8080/jobs?from=1&to=50000000&parts=100"
curl http://localhost:8080/jobs/<job_id>