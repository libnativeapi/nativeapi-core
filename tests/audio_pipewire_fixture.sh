#!/bin/sh
# Restrict the test to synthetic streams and fake PipeWire tools.
set -eu
fixture=$(mktemp -d)
trap 'rm -rf "$fixture"' EXIT
cat > "$fixture/pw-dump" <<'DUMP'
#!/bin/sh
echo '[
 {"metadata":[{"key":"default.audio.sink","value":{"name":"speaker"}}]},
 {"type":"PipeWire:Interface:Node","info":{"props":{"node.name":"mic","object.serial":1,"media.class":"Audio/Source"}}},
 {"type":"PipeWire:Interface:Node","info":{"props":{"node.name":"speaker","object.serial":2,"media.class":"Audio/Sink"}}},
 {"type":"PipeWire:Interface:Node","info":{"props":{"node.name":"test","object.serial":3,"media.class":"Stream/Output/Audio","application.process.id":"456","application.name":"Test"}}}
]'
DUMP
cat > "$fixture/pw-cat" <<'CAT'
#!/bin/sh
[ "$1 $2 $3" = "--record --target 3" ] || exit 1
while true; do
  printf '\000\001\002\003'
  /bin/sleep 0.02
done
CAT
chmod +x "$fixture/pw-cat" "$fixture/pw-dump"
PATH="$fixture" NATIVEAPI_TEST_PIPEWIRE_FIXTURE=1 "$1"
