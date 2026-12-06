#!/bin/sh
# A CGI in plain sh: headers, an empty line, then the body.
printf 'Content-Type: text/plain\r\n\r\n'
echo "Hello from /bin/sh"
echo "method:       $REQUEST_METHOD"
echo "query string: $QUERY_STRING"
echo "client:       $REMOTE_ADDR"
echo "directory:    $(pwd)"
