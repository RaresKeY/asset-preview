#!/usr/bin/env python3
"""Exercise a built demo in an isolated Qt WebEngine window using DOM events."""
import argparse
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import subprocess
import threading
import time

from PySide6.QtCore import QUrl
from PySide6.QtTest import QTest
from PySide6.QtWebEngineCore import QWebEnginePage
from PySide6.QtWebEngineWidgets import QWebEngineView
from PySide6.QtWidgets import QApplication


class Page(QWebEnginePage):
    def javaScriptConsoleMessage(self, level, message, line, source):
        print(level, message, line, source, flush=True)
        if level == QWebEnginePage.JavaScriptConsoleMessageLevel.ErrorMessageLevel:
            self.errors.append(message)


def exercise(url, captures):
    app = QApplication([])
    view = QWebEngineView()
    page = Page(view)
    page.errors = []
    view.setPage(page)
    view.resize(1180, 780)
    view.show()
    view.load(QUrl(url))

    def evaluate(script):
        results = []
        page.runJavaScript("JSON.stringify((() => {const $ = s => document.querySelector(s); "
                           "const click = s => $(s).click(); " + script + "})())", results.append)
        for _ in range(200):
            if results:
                break
            QTest.qWait(25)
        assert results and not page.errors, (script, page.errors)
        return json.loads(results[0]) if results[0] else None

    def check(expression):
        assert evaluate("return " + expression), expression

    def capture(name):
        until = time.monotonic() + 15
        while not evaluate("return Array.from(document.images).every(img => img.complete && img.naturalWidth)"):
            assert time.monotonic() < until, name
            QTest.qWait(100)
        QTest.qWait(1100 if captures else 150)
        check("document.documentElement.scrollWidth <= innerWidth && document.documentElement.scrollHeight <= innerHeight")
        if captures:
            assert view.grab().save(str(captures / (name + ".png")))

    def bounded():
        check("""!$('#popup').hidden && ['left','top'].every(k => $('#popup').getBoundingClientRect()[k] >= 0)
            && $('#popup').getBoundingClientRect().right <= innerWidth
            && $('#popup').getBoundingClientRect().bottom <= innerHeight""")

    try:
        end = time.monotonic() + 45
        while time.monotonic() < end:
            if evaluate("return $('#app') && !$('#app').hidden && $('#picture').naturalWidth > 0"):
                break
            QTest.qWait(100)
        else:
            raise TimeoutError(evaluate("return document.body?.innerText"))
        check("$('#app').dataset.view === 'gallery' && $('#picture').naturalWidth === 900")
        capture("demo-gallery")
        evaluate("""click('#sidebar'); click('#next'); click('#prev')""")
        check("!$('#film').offsetWidth && $('#current span').textContent === 'Ice rover'")
        evaluate("""click('#sidebar'); click('#plus'); click('#send'); click('#inbox')""")
        check("$('#fit').textContent === '125%' && $('#current span').textContent === 'Ice rover'")
        check("$('#inbox span').textContent === '1'")
        bounded()
        capture("demo-inbox")
        evaluate("click('#popup button')")
        check("$('#current span').textContent === 'Submersible' && !$('#inbox span').textContent")
        evaluate("click('#prev'); click('#next'); click('#search'); "
                 "$('#query').value=' SUB  vehicles '; $('#query').dispatchEvent(new Event('input'))")
        check("$('#tiles').childElementCount === 1 && $('#tiles .tile').dataset.key === 'sub'")
        evaluate("$('#query').value=''; $('#query').dispatchEvent(new Event('input')); click('#group')")
        check("document.querySelectorAll('#tiles h2').length === 3")
        capture("demo-overview")
        evaluate("click('.cover')")
        check("$('#strip').childElementCount === 3 && $('.filter span').textContent === 'Vehicles'")
        evaluate("""click('[data-view="projects"]'); $('.pane select').selectedIndex = 1;
            $('.pane select').dispatchEvent(new Event('change'))""")
        check("$('.pane img').src.endsWith('skiff.webp')")
        capture("demo-projects")
        evaluate("click('.pane button'); click('#current')")
        check("$('#jump').open && $('#results').childElementCount === 7")
        evaluate("""click('#results button'); click('#more'); click('#popup button:last-child')""")
        check("$('#stage').className === 'checker' && $('#fit').textContent === '125%'")
        evaluate("click('#fit'); click('#full')")
        check("!$('header').offsetHeight && !$('#film').offsetWidth")
        evaluate("document.dispatchEvent(new KeyboardEvent('keydown',{key:'Escape'}))")
        check("$('header').offsetHeight && $('#film').offsetWidth")
        evaluate("click('#menu'); click('#popup button:nth-child(2)')")
        check("document.documentElement.classList.contains('light')")
        view.resize(390, 780)
        capture("demo-mobile")
        evaluate("click('#send'); click('#send'); click('#inbox')")
        check("$('#send').disabled && $('#inbox span').textContent === '2'")
        bounded()
        capture("demo-mobile-inbox")
        evaluate("click('#popup button:last-child'); click('#menu')")
        bounded()
        evaluate("click('#popup button:nth-child(3)')")
        check("!$('#send').disabled && $('#strip').childElementCount === 6 && $('#fit').textContent === 'Fit'")
        evaluate("""document.dispatchEvent(new KeyboardEvent('keydown', {ctrlKey:true, key:'f'}));
            $('#query').value='∅'; $('#query').dispatchEvent(new Event('input'))""")
        check("document.activeElement === $('#query') && !!$('#tiles .empty')")
        evaluate("click('.empty button'); click('#tiles .tile')")
        check("$('#app').dataset.view === 'gallery' && $('#strip').childElementCount === 6")
        for width, height in [(320, 568), (680, 380), (700, 480), (990, 670), (1260, 810)]:
            view.resize(width, height)
            for mode in ['overview', 'projects', 'single', 'gallery']:
                evaluate(f"""click('button[data-view="{mode}"]')""")
                QTest.qWait(60)
                check("$('#app').scrollWidth <= innerWidth && $('main').clientHeight > 100")
                check("$('header').scrollWidth <= innerWidth && $('header').offsetHeight < 96")
        check("Array.from(document.images).every(img => img.complete && img.naturalWidth > 0)")
        print("Web demo passed", url)
    finally:
        view.close()
        app.processEvents()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("site", help="Build directory or the published Asset Preview Pages URL")
    parser.add_argument("--captures", type=Path)
    args = parser.parse_args()
    if not os.environ.get("DISPLAY") or os.environ.get("ASSET_PREVIEW_TEST_XDISPLAY") != os.environ["DISPLAY"]:
        raise SystemExit("Run under tools/offscreen.sh")
    subprocess.run(["glxinfo", "-B"], check=True)
    if args.captures:
        args.captures.mkdir(exist_ok=True, parents=True)
    if args.site == "https://rareskey.github.io/asset-preview/":
        exercise(args.site, args.captures)
    else:
        root = Path(args.site).resolve(strict=True)
        handler = partial(SimpleHTTPRequestHandler, directory=str(root))
        with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
            threading.Thread(target=server.serve_forever, daemon=True).start()
            try:
                exercise(f"http://127.0.0.1:{server.server_port}/", args.captures)
            finally:
                server.shutdown()
