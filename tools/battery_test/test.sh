#!/bin/bash
# The rules of the charge limit. Usage: tools/battery_test/test.sh
set -e
cd "$(dirname "$0")/../.."
g++ -std=gnu++20 -Wall -fsanitize=address,undefined -Iprojects/common/include tools/battery_test/main.cpp -o /tmp/battery_test
/tmp/battery_test
