#!/bin/sh
SHARED_DIR="/shared"                                                   
LOCK_FILE="${SHARED_DIR}/.lockfile"                                    
CONTAINER_ID=$(hostname)                                               
COUNTER=0                                                              
TEMP_NAME_FILE="/tmp/created_filename.$$"                              

while true; do                                                         
    (                                                                  
        flock -x 200                                                   

        i=1                                                            
        while true; do                                                 
            filename=$(printf "%03d" "$i")                             
            filepath="${SHARED_DIR}/${filename}"                       

            if [ ! -e "$filepath" ]; then                              
                echo "${CONTAINER_ID} ${COUNTER}" > "$filepath"        
                echo "$filename" > "$TEMP_NAME_FILE"                   
                break                                                  
            fi                                                         
            i=$((i + 1))                                               
        done                                                           

    ) 200>"$LOCK_FILE"                                                 

    filename=$(cat "$TEMP_NAME_FILE")                                  
    rm -f "$TEMP_NAME_FILE"                                            

    COUNTER=$((COUNTER + 1))                                           

    sleep 1                                                            

    if [ -n "$filename" ]; then                                        
        rm -f "${SHARED_DIR}/${filename}"                              
    fi                                                                 

done                                                                   