// Remove HTML comments from issue and pull-request form content.

'use strict';

function stripHtmlComments(text) {
    let result = text;

    while (true) {
        const start = result.indexOf('<!--');

        if (start < 0) {
            return result;
        }

        const end = result.indexOf('-->', start + 4);
        result = end < 0 ? result.slice(0, start) : result.slice(0, start) + result.slice(end + 3);
    }
}

module.exports = { stripHtmlComments };
