// SPDX-License-Identifier: GPL-2.0-only
import System from 'system';
import {actions, dockPage, gesture, placement} from './gestures.js';

let failed = 0;
function check(condition, message) {
    if (condition)
        return;
    failed += 1;
    printerr(`FAIL ${message}`);
}

const rect = {x: 10, y: 20, width: 400, height: 300};
check(placement(rect, 100, 40, 0, 16)[0] === 26, 'left reach');
check(placement(rect, 100, 40, 1, 16)[0] === 160, 'center reach');
check(placement(rect, 100, 40, 2, 16)[0] === 294, 'right reach');
check(placement(rect, 100, 40, 1, 16)[1] === 264, 'bottom gap');
check(placement(rect, 500, 40, 1, 16)[0] === 10, 'wider than the screen stays inside');

check(gesture(0, 0, 100, 44, 0) === 'tap', 'tap');
check(gesture(4, 3, 500, 44, 4) === 'hold', 'hold');
check(gesture(0, -50, 200, 44, 50) === 'up', 'swipe up');
check(gesture(0, -120, 200, 44, 120) === 'far-up', 'long swipe up');
check(gesture(-60, 10, 200, 44, 60) === 'left', 'swipe left');
check(gesture(60, 10, 200, 44, 60) === 'right', 'swipe right');
check(gesture(30, -30, 200, 44, 30) === null, 'diagonal is ignored');
check(gesture(10, 0, 100, 44, 20) === null, 'short travel after a wander is ignored');

for (const id of ['switch', 'overview', 'apps', 'keyboard', 'none'])
    check(Object.hasOwn(actions, id), `action ${id}`);

const first = dockPage(['a', 'b'], ['c', 'a', 'd'], ['d', 'old'], 4, 0);
check(first.visible.join('') === 'abdc', 'favorites first, stable tasks without duplicates');
check(!first.paged, 'exact fit requires no arrows');
const many = dockPage([], ['a', 'b', 'c', 'd', 'e', 'f'], [], 5, 1);
check(many.last === 1 && many.visible.join('') === 'def', 'arrows leave space for three tasks');
check(dockPage([], ['a'], [], 3, 4).page === 0, 'clamp page after closing tasks');
check(!dockPage([], [], [], 3, 0).visible.length, 'empty dock');
check(dockPage([], ['a', 'b', 'c', 'd'], [], 3, 3).visible[0] === 'd', 'narrow dock');

if (failed) {
    printerr(`${failed} failed`);
    System.exit(1);
}
print('gestures ok');
