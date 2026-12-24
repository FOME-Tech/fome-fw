#!/bin/bash

# file gen_config_board.sh
#        for example ./gen_config_board.sh hellen/hellen128 hellen128 rusefi_hellen128mercedes.ini
#                 or ./gen_config_board.sh hellen/hellen128 hellen128
# which is short for ./gen_config_board.sh hellen/hellen128 hellen128 rusefi_hellen128.ini

set -euo pipefail

echo "This script reads fome_config.txt and produces firmware persistent configuration headers"
echo "the storage section of rusefiXXX.ini is updated as well"

if [ -z "$1" ]; then
	echo "Board name parameter expected"
	exit 1
fi

BOARD_DIR=$1
SHORT_BOARDNAME=$2
INI="fome_${SHORT_BOARDNAME}.ini"

echo "BOARD_DIR=${BOARD_DIR} SHORT_BOARDNAME=${SHORT_BOARDNAME}"

PREPEND_FILE=${BOARD_DIR}/prepend.txt

# Allow the next command to fail, the board may not have a BOARD_SPECIFIC_URL
set +e
BOARD_SPECIFIC_URL=$(cat $PREPEND_FILE | grep MAIN_HELP_URL | cut -d " " -f 3 | sed -e 's/^"//' -e 's/"$//')
set -euo pipefail

echo "BOARD_SPECIFIC_URL=[$BOARD_SPECIFIC_URL] for [$SHORT_BOARDNAME] from [$BOARD_DIR]"
if [ "" = "$BOARD_SPECIFIC_URL" ]; then
  BOARD_SPECIFIC_URL=https://wiki.fome.tech/
fi
echo "BOARD_SPECIFIC_URL=[$BOARD_SPECIFIC_URL]"

# The first part of the TunerStudio signature: a release build's name (the workflow's "Release Build Name"),
# else the branch, else the commit when HEAD is detached, as it is when CI checks out a tag or a PR
BUILD_NAME=${FOME_BUILD_NAME:-$(git branch --show-current 2>/dev/null || true)}
BUILD_NAME=${BUILD_NAME:-$(git rev-parse --short HEAD 2>/dev/null || true)}
# It ends up in a quoted string in the ini and the C headers
BUILD_NAME=$(printf '%s' "$BUILD_NAME" | tr -c 'A-Za-z0-9_-' '_')
echo "BUILD_NAME=[$BUILD_NAME]"

# work in progress: migrating to fome_${BUNDLE_NAME}.txt
java \
	-DSystemOut.name=logs/gen_config_${SHORT_BOARDNAME} \
	-jar ../java_tools/ConfigDefinition.jar \
	-readfile OUTPUTS_SECTION_FROM_FILE generated/output_channels.ini \
	-readfile DATALOG_SECTION_FROM_FILE generated/data_logs.ini \
	-triggerInputFolder ../unit_tests \
	-field_lookup_file generated/value_lookup_generated.cpp generated/value_lookup_generated.md \
	-java_destination ../java_console/generated/src/main/java/com/rusefi/config/generated/Fields.java \
	-initialize_to_zero false \
	-branch "$BUILD_NAME" \
	-ts_template ./tunerstudio/tunerstudio.template.ini \
	-ts_output_name ./tunerstudio/generated/${INI} \
	-board ${BOARD_DIR} \
	-boardName ${SHORT_BOARDNAME} \
	-prepend generated/total_live_data_generated.h \
	-prepend integration/fome_config_shared.txt \
	-prepend ${BOARD_DIR}/prepend.txt \
	-definition integration/fome_config.txt \
	-enumInputFile controllers/algo/engine_types.h \
	-enumInputFile controllers/algo/rusefi_enums.h \
	-enumInputFile controllers/algo/rusefi_hw_enums.h \
	-c_defines        generated/rusefi_generated.h \
	-c_destination    generated/engine_configuration_generated_structures.h \
	-makefileDep      .dep/generated_config_outputs.mk


[ $? -eq 0 ] || { echo "ERROR generating TunerStudio config for ${BOARD_DIR}"; exit 1; }

hw_layer/mass_storage/create_ini_image.sh ./tunerstudio/generated/${INI} ./generated/ramdisk_image.h 1088 ${SHORT_BOARDNAME} ${BOARD_SPECIFIC_URL}
# ConfigDefinition doesn't know about this one
echo "CONFIG_GENERATED_FILES += generated/ramdisk_image.h" >> .dep/generated_config_outputs.mk

echo "Happy ${SHORT_BOARDNAME}!"
exit 0
