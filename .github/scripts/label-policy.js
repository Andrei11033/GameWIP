// Shared canonical primary-label vocabulary for repository automation.

'use strict';

const ALLOWED_TYPE_LABELS = new Set(['type:bug', 'type:feature', 'type:task', 'type:decision', 'type:release']);
const PRIORITY_ORDER = Object.freeze({
    'priority:high': 3,
    'priority:normal': 2,
    'priority:low': 1,
});
const ALLOWED_PRIORITY_LABELS = new Set(Object.keys(PRIORITY_ORDER));

function isCanonicalAreaLabel(label) {
    return /^area:[a-z0-9]+(?:-[a-z0-9]+)*$/.test(label);
}

module.exports = { ALLOWED_PRIORITY_LABELS, ALLOWED_TYPE_LABELS, PRIORITY_ORDER, isCanonicalAreaLabel };
