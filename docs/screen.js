'use strict';
(() => {
  const byId = id => document.getElementById(id);
  const cfg = document.body.dataset;
  const args = new URLSearchParams(location.search);
  const labels = {
    en: {
      type:'Offline installer', build:'Preparing your installer', ready:'Your installer is ready',
      initial:'Download the offline installer', issue:'Could not prepare the installer',
      idleHint:'One .sh file for your R36S. The handheld can stay offline.',
      work:'Checking each component before saving the file.',
      complete:'If the download didn’t start, use the button below.',
      network:'Check your connection to GitHub and try again. Nothing was saved.',
      integrity:'The file did not pass its checks. Reload this page before trying again.',
      unsupported:'Open this page in a recent browser over HTTPS.',
      download:'Download .sh', retry:'Try again', save:'Save .sh', waiting:'Preparing…',
      transfer:'Copy both to your SD card', game:'Your full classic Steam folder',
      script:'The file you just downloaded', last:'Open Ports on your R36S and run the installer. No Wi-Fi or extra ZIP required.',
      note:'The Definitive Edition is not supported.', source:'Instructions & credits', checks:'File checksum',
      privacy:'Your Steam files stay on your computer. This page only downloads the installer components.',
      port:'Place these side by side in the ports folder.'
    },
    uk: {
      type:'Автономний інсталятор', build:'Готую інсталятор', ready:'Інсталятор готовий',
      initial:'Завантажити інсталятор', issue:'Не вдалося підготувати інсталятор',
      idleHint:'Один файл .sh для R36S. Консолі не потрібен інтернет.',
      work:'Перевіряю кожен компонент перед збереженням.',
      complete:'Якщо завантаження не почалося, натисни кнопку нижче.',
      network:'Перевір з’єднання з GitHub і спробуй ще раз. Файл не збережено.',
      integrity:'Файл не пройшов перевірку. Онови сторінку та повтори спробу.',
      unsupported:'Відкрий цю сторінку через HTTPS у сучасному браузері.',
      download:'Завантажити .sh', retry:'Повторити', save:'Зберегти .sh', waiting:'Підготовка…',
      transfer:'Скопіюй на картку пам’яті', game:'Повна папка класичної гри зі Steam',
      script:'Щойно завантажений файл', last:'Відкрий Ports на R36S і запусти інсталятор. Wi-Fi й окремий ZIP не потрібні.',
      note:'The Definitive Edition не підходить.', source:'Інструкція та подяки', checks:'Контрольна сума',
      privacy:'Файли Steam залишаються на твоєму ПК. Ця сторінка завантажує лише компоненти інсталятора.',
      port:'Поклади ці два елементи поруч у папку ports.'
    }
  };
  let lang = args.get('lang') === 'uk' ? 'uk' : 'en';
  let phase = 'idle', detail = 'idleHint', result = '', done = 0;
  const size = Number(cfg.size);
  const button = byId('download');
  const track = byId('track');
  const mb = n => (n/1000000).toLocaleString(lang === 'uk' ? 'uk-UA' : 'en-US',
    {minimumFractionDigits:1, maximumFractionDigits:1});
  function meter() {
    const pct = phase === 'done' ? 100 : Math.min(99,Math.floor(done/size*100));
    byId('percent').textContent = pct + '%';
    track.value = pct;
    byId('amount').textContent = mb(done)+' / '+mb(size)+(lang === 'uk' ? ' МБ' : ' MB');
  }
  function render() {
    const dict = labels[lang];
    document.documentElement.lang = lang;
    for (const el of document.querySelectorAll('[data-t]')) el.textContent = dict[el.dataset.t];
    for (const el of document.querySelectorAll('[data-lang]'))
      el.setAttribute('aria-pressed', el.dataset.lang === lang ? 'true' : 'false');
    document.body.dataset.phase = phase;
    const keys = {idle:['initial','download'], active:['build','waiting'], failed:['issue','retry'], done:['ready','save']}[phase];
    byId('heading').textContent = dict[keys[0]];
    byId('button-text').textContent = dict[keys[1]];
    byId('hint').textContent = dict[detail];
    byId('source').hash = lang === 'uk' ? 'українська' : 'english';
    button.disabled = phase === 'active';
    meter();
  }
  function save() {
    const a = document.createElement('a');
    a.href = result;
    a.download = cfg.filename;
    document.body.appendChild(a);
    a.click();
    a.remove();
  }
  async function start() {
    if (phase === 'active') return;
    if (result) { save(); return; }
    phase = 'active'; detail = 'work'; done = 0; render();
    try {
      if (!window.isSecureContext || !window.crypto || !crypto.subtle || !window.fetch)
        throw Error('unsupported');
      const source = await R36SBuilder.read('./v'+cfg.version+'.json',0,cfg.manifest);
      const manifest = JSON.parse(new TextDecoder().decode(source));
      if (manifest.filename !== cfg.filename || manifest.version !== cfg.version ||
          manifest.size !== size || manifest.sha256 !== byId('sum').textContent)
        throw Error('integrity');
      const data = await R36SBuilder.assemble(manifest,(n) => { done = n; meter(); });
      result = URL.createObjectURL(new Blob([data],{type:'application/octet-stream'}));
      phase = 'done'; detail = 'complete'; render();
    } catch (e) {
      phase = 'failed';
      detail = e.message === 'unsupported' ? 'unsupported' :
        ['length','manifest','integrity'].includes(e.message) ? 'integrity' : 'network';
      render();
      return;
    }
    save();
  }
  for (const el of document.querySelectorAll('[data-lang]')) {
    el.addEventListener('click',()=>{ lang = el.dataset.lang; render(); });
  }
  button.addEventListener('click',start);
  render();
  if (args.get('get') === cfg.version) start();
})();
