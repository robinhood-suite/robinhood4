#!/bin/sh -x

kill -9 $(sudo lsof -t -i:27017)
rm -rf /tmp/mongodb-27017.sock
rm -f /var/lib/mongo/mongod.lock
rm -f /var/run/mongodb/mongod.pid
mkdir -p  /var/run/mongodb/
touch /var/run/mongodb/mongod.pid
chown -R  mongod:mongod /var/run/mongodb/
chown mongod:mongod /var/run/mongodb/mongod.pid
