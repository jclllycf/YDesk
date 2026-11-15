// Isolated headless test of the local authored harness, using existing tooling.
// Usage: node run_studio_reference.cjs <playwright package> <chromium exe> <output>
const fs = require('node:fs');
const path = require('node:path');
const {chromium} = require(process.argv[2]);
(async () => {
  const out = path.resolve(process.argv[4]);
  fs.mkdirSync(out, {recursive:true});
  const context = await chromium.launchPersistentContext(path.join(out, 'test-browser-profile'), {
    executablePath: process.argv[3], headless:true, viewport:{width:1100,height:1000},
    args:['--no-first-run','--no-default-browser-check','--disable-background-networking'],
    timeout:30000
  });
  try {
    const page = context.pages()[0] || await context.newPage();
    page.on('pageerror', e => console.error(e.message));
    await page.goto('http://127.0.0.1:8143/', {waitUntil:'networkidle',timeout:30000});
    await page.waitForFunction(() => document.querySelector('#status').textContent.startsWith('Ready'), {timeout:30000});
    await page.getByRole('button', {name:'Run reference suite',exact:true}).click();
    await page.waitForFunction(() => /Reference suite (complete|failed)/.test(document.querySelector('#status').textContent), {timeout:60000});
    const status = await page.locator('#status').textContent();
    fs.writeFileSync(path.join(out,'reference-status.txt'),status);
    await page.screenshot({path:path.join(out,'reference-page.png'),fullPage:true});
    console.log(status);
    if (!status.startsWith('Reference suite complete:')) process.exitCode=1;
  } finally { await context.close(); }
})().catch(e => {console.error(e);process.exitCode=1;});
