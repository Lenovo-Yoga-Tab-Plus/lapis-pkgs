// SPDX-License-Identifier: GPL-2.0-only
import System from 'system';
import {DockEdge, dockVisibility, backlightValue, swipeTarget, actions, dockPage, gesture, placement, meetsDock, fitAboveDock, quickColumns, quickOrder} from './gestures.js';

let failed = 0;
function check(condition, message) {
    if (condition)
        return;
    failed += 1;
    printerr(`FAIL ${message}`);
}

for (const fullscreen of [false, true]) {
    const game = {game: true, fullscreen};
    const bar = dockVisibility(game);
    check(bar.available && bar.compact && bar.collapsed, 'game retains a compact grip');
    const overview = dockVisibility({...game, overview: true});
    check(overview.available && !overview.compact && !overview.collapsed, 'overview reveals game dock');
    const keyboard = dockVisibility({...game, keyboard: true});
    check(keyboard.available && keyboard.compact && !keyboard.collapsed, 'keyboard holds game dock open');
    check(!dockVisibility({...game, locked: true, overview: true}).available, 'lock hides game grip');
    check(!dockVisibility({...game, hiddenApp: true}).available, 'explicit hide is respected');
}
check(!dockVisibility({game: false, fullscreen: false}).compact, 'exit restores normal hide policy');
check(dockVisibility({game: false, fullscreen: true}).collapsed, 'fullscreen still collapses');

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

const dock = {x: 100, y: 744, width: 1280, height: 56};
const floating = {x: 180, y: 450, width: 520, height: 320};
check(meetsDock(floating, dock), 'floating window intersects dock');
check(meetsDock({...floating, y: 424}, dock), 'touching reserved edge triggers Intellihide');
check(!meetsDock({...floating, y: 423}, dock), 'gap above dock');
check(!meetsDock({...floating, x: 1380}, dock), 'neighbor monitor');
check(!meetsDock({...floating, y: 800}, dock), 'monitor below');
check(fitAboveDock(floating, 32, 744, true).y === 424, 'move floating window up');
check(!fitAboveDock(floating, 32, 772, true), 'window fits above reveal tab');
const tall = {...floating, height: 760};
check(fitAboveDock(tall, 32, 744, true).height === 712, 'fit between panel and dock');
check(fitAboveDock(tall, 32, 744, false).height === 760, 'respect fixed size');
check(!fitAboveDock({...tall, y: 32}, 32, 744, false), 'no repeated repositioning');

const range = {min: 20, max: 2047};
check(backlightValue(range, -2) === 20, 'respect hardware backlight minimum');
check(backlightValue(range, 38) === 790, 'reading level follows hardware range');
check(backlightValue(range, 104) === 2047, 'clamp backlight maximum');
check(swipeTarget('far-up', 1.5, 0, 200) === 2, 'long swipe to app grid');
check(swipeTarget('up', 0.8, 0, 300) === 1, 'slow swipe to Overview');
check(swipeTarget(null, 0.45, 0.008, 50) === 1, 'quick flick');
check(swipeTarget(null, 0.45, 0.008, 200) === 0, 'cancel after pausing');
check(swipeTarget(null, 0.2, -0.01, 30) === 0, 'reverse to cancel');

check(quickColumns(0) === 2, 'default columns');
check(quickColumns(3) === 3, 'three columns');
check(quickColumns(8) === 6, 'column count stays within the menu');
check(quickOrder(['a', 'b', 'c'], ['c', 'a']).join() === 'c,a,b', 'saved order keeps new tiles');

const monitor = {x: -1100, y: 95, width: 1050, height: 820};
for (const [index, inward] of [[0, [0, -60]], [1, [0, 60]], [2, [60, 0]], [3, [-60, 0]]]) {
    const edge = new DockEdge(index);
    const local = edge.local(monitor);
    const strip = edge.strip(monitor, 57);
    const work = edge.inset(monitor, 57);
    check(JSON.stringify(edge.screen(local)) === JSON.stringify(monitor), 'round trip ' + edge.name);
    check(edge.delta(...inward).join() === '0,-60', 'inward swipe ' + edge.name);
    check(edge.local(strip).y === local.y + local.height - 57 &&
        edge.local(work).height === local.height - 57, 'reserved area ' + edge.name);
    check(meetsDock(edge.local(work), edge.local(strip)), 'intellihide ' + edge.name);
}

if (failed) {
    printerr(`${failed} failed`);
    System.exit(1);
}
print('gestures ok');
