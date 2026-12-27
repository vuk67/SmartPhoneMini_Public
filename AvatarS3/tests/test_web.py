"""Browser smoke test against a simulated device. No board or game account required."""
import os
import struct
from pathlib import Path

from playwright.sync_api import expect, sync_playwright

HTML = Path(__file__).resolve().parents[1] / "main" / "index.html"


def test_dashboard():
    state = dict(storage=True, jar=True, busy=False, auto=True, stopping=False, waiting=True,
                 ip="", rssi=0, uptime=3700, ram=3145728, message="", ime=False,
                 secret=False, session=31)
    commands, uploads, errors = [], [], []

    def device(route):
        req = route.request
        path = req.url.split("/")[-1]
        if not path:
            return route.fulfill(path=HTML, content_type="text/html")
        if req.headers.get("x-admin") != "local-test":
            return route.fulfill(status=401, body="Sai mã quản lý.")
        if path == "status":
            return route.fulfill(json=state)
        if path == "cmd":
            data = req.post_data_json
            commands.append(data)
            if data["op"] in ("start", "restart", "stop"):
                state.update(busy=data["op"] != "stop", waiting=False)
            elif data["op"] == "wifi":
                state.update(ip="192.168.1.45", rssi=-52)
            return route.fulfill(body="OK")
        if path == "frame":
            if req.headers.get("x-frame") == "1":
                return route.fulfill(status=204)
            return route.fulfill(body=struct.pack("<HH", 0xf800, 0x07e0) * 38400,
                                 headers={"X-Frame": "1", "X-Size": "240x320"})
        if path == "jar":
            uploads.append(req.post_data_buffer)
            return route.fulfill(body="OK")
        return route.fulfill(status=404)

    with sync_playwright() as p:
        browser = p.chromium.launch(executable_path=os.environ.get("CHROMIUM", "/usr/bin/chromium"))
        page = browser.new_page(viewport={"width": 375, "height": 812})
        page.route("**/*", device)
        page.on("pageerror", lambda error: errors.append(str(error)))
        page.goto("http://avatar.test/")
        page.fill("#password", "invalid")
        page.click("#login button")
        expect(page.locator("#note")).to_have_text("Sai mã quản lý.")
        page.fill("#password", "local-test")
        page.click("#login button")
        expect(page.locator("#state")).to_have_text("Chờ Wi-Fi")
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        page.fill("#ssid", "Test WiFi")
        page.click("#station button")
        expect(page.locator("#ip")).to_have_text("192.168.1.45")
        page.click("#start")
        expect(page.locator("#state")).to_have_text("Đang chạy")
        expect(page.locator("#placeholder")).to_be_hidden()
        assert page.eval_on_selector("#screen", "c=>Array.from(c.getContext('2d').getImageData(0,0,2,1).data)") == [
            255, 0, 0, 255, 0, 255, 0, 255]
        page.get_by_role("button", name="OK", exact=True).click()
        page.click("#screen")
        state.update(ime=True, secret=True)
        expect(page.locator("#entry")).to_have_attribute("type", "password")
        page.fill("#entry", "văn bản")
        page.click("#ime button")
        page.click("#restart")
        page.click("#stop")
        expect(page.locator("#state")).to_have_text("Đã dừng")
        page.click("#jarLabel")
        page.set_input_files("#file", {"name":"test.jar", "mimeType":"application/java-archive", "buffer":b"test"})
        page.click("#send")
        expect(page.locator("#note")).to_contain_text("Đã cài")
        assert uploads == [b"test"]
        assert [x["down"] for x in commands if x["op"]=="key" and x["code"]==-5] == [True, False]
        assert [x["kind"] for x in commands if x["op"]=="touch"] == ["down", "up"]
        assert {"op":"text","session":31,"text":"văn bản"} in commands
        assert any(x["op"]=="restart" for x in commands)
        page.set_viewport_size({"width": 1280, "height": 900})
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        page.click("#logout")
        expect(page.locator("#dashboard")).to_be_hidden()
        assert not errors, errors
        browser.close()


if __name__ == "__main__":
    test_dashboard()
    print("Dashboard smoke test passed")
