/* Horizontal installation uses the existing fields, handlers and backend status. */
(() => {
  const get = id => document.getElementById(id);
  const install = get('install');
  const pages = ['Arquivos do jogo', 'Preparar jogo'];
  install.classList.add('installation-wizard');
  const root = document.createElement('div'); root.id = 'install-flow';
  i18n.html(root, `<div class="flow-shell">
    <nav class="flow-steps" aria-label="Etapas da instalação">${pages.map((label, i) => `<button type="button" id="flow-step-${i}" data-flow-step="${i}" aria-controls="flow-panel-${i}"><b aria-hidden="true"></b><span>${label}<small></small></span></button>`).join('')}</nav>
    <div class="flow-window"><div class="flow-track">${pages.map((label, i) => `<section class="flow-page" id="flow-panel-${i}" aria-labelledby="flow-heading-${i}"><header class="flow-page-head"><h2 tabindex="-1" id="flow-heading-${i}">${label}</h2></header></section>`).join('')}</div></div>
    <footer class="flow-footer"><button type="button" class="ghost" id="flow-back">← Voltar</button><p id="flow-guidance" role="status"></p><button type="button" class="primary" id="flow-next">Preparar jogo</button></footer>
  </div>`);
  install.append(root);
  get('flow-panel-0').append(get('step-files'));
  const tools = get('prepare-tools');
  get('flow-panel-1').append(tools, get('step-build'));
  let step = 0, status = null, initial = true;
  let files = false, done = false;
  function draw() {
    root.querySelector('.flow-track').style.transform = `translateX(-${step * 100}%)`;
    const complete = [files, done];
    for (let i = 0; i < pages.length; i++) {
      const button = get(`flow-step-${i}`), page = get(`flow-panel-${i}`);
      button.classList.toggle('completed', complete[i]);
      if (i === step) button.setAttribute('aria-current', 'step'); else button.removeAttribute('aria-current');
      button.querySelector('b').textContent = complete[i] ? '✓' : i + 1;
      i18n.text(button.querySelector('small'), complete[i] ? 'Concluído' : '');
      page.inert = i !== step; page.setAttribute('aria-hidden', String(i !== step));
    }
    get('flow-back').disabled = step === 0;
    const next = get('flow-next');
    next.hidden = step === 1;
    next.disabled = step === 0 && !done && get('build').disabled;
    i18n.text(next, done ? 'Ir para Jogar →' : 'Preparar jogo');
    i18n.text(get('flow-guidance'), !files && !done ? 'Selecione base, atualização 4.0.1 e chaves, ou uma pasta extraída válida.' : '');
  }
  function go(next) {
    if (next < 0 || next >= pages.length) return;
    step = next; draw();
    get('flow-heading-' + step).focus({preventScroll: true});
  }
  get('flow-back').onclick = () => go(0);
  get('flow-next').onclick = () => done ? showTab('play') : get('build').click();
  root.querySelector('.flow-steps').onclick = event => { const button = event.target.closest('[data-flow-step]'); if (button) go(Number(button.dataset.flowStep)); };
  root.querySelector('.flow-steps').onkeydown = event => {
    if (!['ArrowLeft', 'ArrowRight', 'Home', 'End'].includes(event.key)) return;
    event.preventDefault();
    const next = event.key === 'Home' ? 0 : event.key === 'End' ? pages.length - 1 : step + (event.key === 'ArrowRight' ? 1 : -1);
    go(next); get(`flow-step-${step}`).focus({preventScroll: true});
  };
  let touch = null;
  const viewport = root.querySelector('.flow-window');
  viewport.addEventListener('touchstart', event => { if (!event.target.closest('input, select, textarea, button')) touch = [event.touches[0].clientX, event.touches[0].clientY]; }, {passive: true});
  viewport.addEventListener('touchend', event => {
    if (!touch) return;
    const dx = event.changedTouches[0].clientX - touch[0], dy = event.changedTouches[0].clientY - touch[1]; touch = null;
    if (Math.abs(dx) > 65 && Math.abs(dx) > Math.abs(dy) * 1.5) go(step + (dx < 0 ? 1 : -1));
  }, {passive: true});
  let lastWheel = 0, wasPreparing = false, lastSetupState;
  viewport.addEventListener('wheel', event => {
    if (Math.abs(event.deltaX) < 20 || Math.abs(event.deltaX) <= Math.abs(event.deltaY)) return;
    event.preventDefault();
    if (Date.now() - lastWheel > 500) { lastWheel = Date.now(); go(step + (event.deltaX > 0 ? 1 : -1)); }
  }, {passive: false});
  function updateStatus() {
    if (!status) return;
    files = gameFilesReady(status);
    const existing = !!(status.candidate || status.installed);
    const setupState = status.setup.state;
    const preparingTools = setupState === 'running';
    const setupInterrupted = ['failed', 'cancelled'].includes(setupState);
    const preparing = preparingTools || get('step-build').dataset.state === 'running';
    done = get('step-build').dataset.state === 'done';
    if (setupState !== lastSetupState) {
      if (preparingTools || setupInterrupted) tools.open = true;
      else if (lastSetupState === 'running' && setupState === 'done') tools.open = false;
      lastSetupState = setupState;
    }
    if ((preparing && !wasPreparing) || (initial && (existing || setupInterrupted
        || ['failed', 'cancelled'].includes(status.build.state)))) step = 1;
    initial = false;
    wasPreparing = preparing;
    get('build').disabled = get('build').dataset.busy === 'true' || !files;
    draw();
  }
  window.addEventListener('installationstatus', event => { status = event.detail; updateStatus(); });
  window.addEventListener('installationfileschange', updateStatus);
  window.addEventListener('installationpreparing', () => go(1));
  window.addEventListener('languagechange', draw);
  draw();
})();
