FROM nodered/node-red:latest
# Same Dashboard 2 version as the Mac setup.
RUN npm install --no-audit --no-fund @flowfuse/node-red-dashboard@1.36.1
COPY settings.js /usr/src/node-red/cloud-settings.js
COPY flows.json /usr/src/node-red/seed-flows.json
# settings.js is copied into /data on every start (the image healthcheck reads /data/settings.js).
# Seed the T28 flow on first start only (the base image ships a sample /data/flows.json,
# so a marker file is used); later edits in the editor stay in the /data volume.
ENTRYPOINT ["sh", "-c", "[ -f /data/.t28-seeded ] || { cp /usr/src/node-red/seed-flows.json /data/flows.json && touch /data/.t28-seeded; }; cp /usr/src/node-red/cloud-settings.js /data/settings.js; exec ./entrypoint.sh --settings /data/settings.js"]
