#!/bin/sh
set -e                                                                 

COUNT="${1:-1}"                                                        
VOLUME="shared_volume"                                                 
IMAGE="lab2"                                                           

case "$COUNT" in
    ''|*[!0-9]*)
        echo "Ошибка: количество должно быть целым положительным числом." >&2
        echo "Использование: $0 [COUNT]" >&2
        exit 1
        ;;
esac

if [ "$COUNT" -lt 1 ]; then                                            
    echo "Ошибка: количество должно быть >= 1." >&2                    
    exit 1                                                             
fi                                                                     

if ! docker volume inspect "$VOLUME" >/dev/null 2>&1; then             
    echo "Создание тома ${VOLUME}..."                                  
    docker volume create "$VOLUME" >/dev/null                          
fi                                                                     

echo "Запуск ${COUNT} контейнер(ов)..."                                
i=1                                                                    
while [ "$i" -le "$COUNT" ]; do                                        
    if docker ps -a --format '{{.Names}}' | grep -qx "fm-$i"; then     
        echo "  Контейнер fm-$i уже существует — пропускаю." >&2       
    else                                                               
        docker run -d --name "fm-$i" -v "$VOLUME:/shared" "$IMAGE" >/dev/null  
        echo "  fm-$i запущен."                                        
    fi                                                                 
    i=$((i + 1))                                                       
done                                                                   

echo                                                                   
echo "Активные контейнеры:"                                            
docker ps --filter "name=fm-" --format "table {{.Names}}\t{{.Status}}" 