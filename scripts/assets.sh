#!/bin/bash
set -euo pipefail
grep 'riv$' SHA256SUMS | shasum -a 256 -c -
sample=${RIVE_SAMPLE:-stage}
case $sample in stage|rating|benchmark) ;; *) echo 'RIVE_SAMPLE must be stage, rating or benchmark'; exit 2;; esac
rm -rf build/assets
mkdir -p build/assets/{.godot,addons/rive}
cp example/project.godot deps/rating.riv build/assets/
if [[ $sample == benchmark ]]; then
  cp deps/runtime/tests/unit_tests/assets/{car_widgets_v01,data_viz_demo,jellyfish_test}.riv build/assets/
  cp example/benchmark.gd build/assets/stage.gd
  cp example/stage.tscn build/assets/
else
  cp "example/$sample.gd" build/assets/
  cp "example/$sample.tscn" build/assets/stage.tscn
fi
if [[ $sample == stage ]]; then
  cp example/school.gd deps/runtime/tests/unit_tests/assets/{jellyfish_test,drag_event,light_switch,click_event}.riv build/assets/
fi
cp example/addons/rive/{rive.gdextension,rive_control.gd} build/assets/addons/rive/
echo res://addons/rive/rive.gdextension > build/assets/.godot/extension_list.cfg
echo 'list=[]' > build/assets/.godot/global_script_class_cache.cfg
