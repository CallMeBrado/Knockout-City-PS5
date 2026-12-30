#!/bin/bash
# The console part's tests, in WSL, after build-title.sh (which leaves the patched sources): bash signin/test/run-console.sh
set -e
D="$(cd "$(dirname "$0")" && pwd)"; . "$D/../../env.sh"; P=$T/prospero-win; O=/dev/shm/koc-console; rm -rf $O; mkdir -p $O/pictures $O/certs "$D/../../out/signin-screens"
[ -f "$P/koc/koc_gnutls.h" ] || { echo "run build-title.sh first"; exit 1; }
for kind in real test; do
    mkdir -p $O/$kind/koc/test; for d in native src include wine; do ln -s "$P/$d" $O/$kind/$d; done
    cp "$D"/../*.c "$D"/../*.h $O/$kind/koc/; cp "$P/koc/koc_gnutls.h" $O/$kind/koc/; cp "$D/console.c" $O/$kind/koc/test/
done
cd $O/certs
for ca in ca other; do openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout $ca.key -out $ca.pem -subj "/CN=Test $ca" -days 30 -addext basicConstraints=critical,CA:TRUE 2>/dev/null; done
printf 'subjectAltName=DNS:api.kocity.cc\nextendedKeyUsage=serverAuth\nbasicConstraints=CA:FALSE\n' > leaf.ext
for one in good:ca stranger:other; do n=${one%:*}; c=${one#*:}
    openssl req -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout $n.key -out $n.csr -subj /CN=api.kocity.cc 2>/dev/null
    openssl x509 -req -in $n.csr -CA $c.pem -CAkey $c.key -CAcreateserial -out $n.pem -extfile leaf.ext -days 30 2>/dev/null; done
{ echo 'static const char koc_roots[] ='; sed 's/.*/"&\\n"/' ca.pem; echo ';'; } > $O/test/koc/koc_roots.h
L=$P/../foundation/.deps/native/ps5-payload-sdk/target/lib
python3 "$D/flatten.py" "$APP/release/PPSA99995/win/wine/lib/wine/x86_64-unix/libgnutls.prx" $O/gnutls.flat $L/libSceLibcInternal.so $L/libkernel.so &
for kind in real test; do (cd $O/$kind/koc; gcc -std=c11 -D_GNU_SOURCE '-Dsin_len=sin_zero[0]' -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -o $O/console-$kind test/console.c koc_ps5.c koc_ui.c koc_api.c koc_net.c ../wine/ps5/pw_wine_prx.c -ldl -lpthread) & done; wait
ASAN_OPTIONS=detect_leaks=0 python3 "$D/console-test.py" $O/console-real $O/console-test $O/gnutls.flat $O/certs $O/pictures && python3 "$D/pictures.py" $O/pictures "$D/../../out/signin-screens"
