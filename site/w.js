// wlang.dev: colours W code in <pre class="w"> and makes copy buttons work. No dependencies.
(function () {
    const keywords = new Set(["fun", "dec", "ret", "log", "say", "when", "lest", "elf", "nor", "else",
        "loop", "while", "until", "forever", "in", "skip", "stop", "pod", "ref", "use", "ext", "lib",
        "and", "or", "not", "is", "mod", "true", "false"]);
    const types = new Set(["num", "real", "chr", "str", "bool", "zil", "vec"]);

    function escape(text) {
        return text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
    }

    function colour(source) {
        // comments, strings, chars, numbers, words; everything else as it is
        const token = /(--.*$)|("(?:\\.|[^"\\])*")|('(?:\\.|[^'\\])')|(\b\d+(?:\.\d+)?\b)|([A-Za-z_]\w*)/gm;
        let html = "", last = 0, m;
        while ((m = token.exec(source))) {
            html += escape(source.slice(last, m.index));
            const [text, comment, string, chr, number, word] = m;
            if (comment) html += '<span class="co">' + escape(text) + "</span>";
            else if (string || chr) html += '<span class="st">' + escape(text) + "</span>";
            else if (number) html += '<span class="nu">' + text + "</span>";
            else if (keywords.has(word)) html += '<span class="kw">' + text + "</span>";
            else if (types.has(word)) html += '<span class="ty">' + text + "</span>";
            else html += escape(text);
            last = token.lastIndex;
        }
        return html + escape(source.slice(last));
    }

    document.querySelectorAll("pre.w code").forEach(function (code) {
        code.innerHTML = colour(code.textContent);
    });

    document.querySelectorAll(".copy").forEach(function (button) {
        button.addEventListener("click", function () {
            const text = button.parentElement.querySelector("code").textContent;
            navigator.clipboard.writeText(text).then(function () {
                button.textContent = "copied";
                setTimeout(function () { button.textContent = "copy"; }, 1400);
            });
        });
    });
})();
