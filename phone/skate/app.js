// Skate: the skate menu of vise-skate as a phone app. The rows come from the plugin (pad_menu.cpp, page_json), so a new
// setting there shows here without a change. phone-kit passes phone.call('skate.menu', ask) to the plugin and back.
(function () {
  'use strict';
  const screen = document.getElementById('screen');
  let now = null; // the page on screen, as the plugin sent it
  let busy = false;

  function el(tag, attrs, ...kids) {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (v === undefined || v === null || v === false) continue;
      if (k === 'class') e.className = v;
      else if (k === 'text') e.textContent = v;
      else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
      else e.setAttribute(k, v === true ? '' : v);
    }
    for (const kid of kids) if (kid) e.append(kid);
    return e;
  }

  // The page is in the address (#4,-1), so B goes back through the pages by itself.
  const wanted = () => {
    const [page, group] = location.hash.slice(1).split(',').map(Number);
    return { page: page || 1, group: Number.isFinite(group) ? group : -1 };
  };

  async function ask(more, quiet) {
    if (busy) return; // a held button repeats faster than the game answers
    busy = true;
    const at = more ? { page: now.page, group: now.group } : wanted();
    try {
      const got = await phone.call('skate.menu', { ...at, ...more });
      if (location.hash && (wanted().page !== got.page || wanted().group !== got.group)) return; // left meanwhile
      show(got, !!more);
      if (got.msg && !quiet && window.sv) sv.toast(got.msg, {});
      if (got.leave) phone.close(); // the plugin puts the phone away and does the rest
    } catch (e) {
      if (!now) fail(e);
      else if (window.sv) sv.toast('No answer from the skate mod', { type: 'error' });
    } finally {
      busy = false;
      if (now && (wanted().page !== now.page || wanted().group !== now.group)) ask();
    }
  }

  function fail(e) {
    screen.replaceChildren(
      el('header', { class: 'sv-header' }, el('h1', { class: 'sv-h2', text: 'Skate' })),
      el('p', { class: 'sk-note', text: 'The skate mod did not answer (' + (e.message || e) + ').' }),
      el('button', { class: 'sk-row', autofocus: true, text: 'Try again', onclick: () => ask() }));
  }

  function row(r, i) {
    // A row that shows its own state needs no message on top.
    const quiet = r.v !== undefined || r.on !== undefined || r.k === 'pick';
    const act = (op) => () => ask({ row: i, id: r.id, op }, quiet);
    const key = (s) => i + s;
    const name = el('span', { class: 'sk-name', text: r.t });
    const value = r.v && el('span', { class: 'sk-value', text: r.v });
    const dot = r.rgb && el('span', { class: 'sk-dot', style: 'background:' + r.rgb });
    const chevron = () => el('span', { class: 'sk-chevron', text: '\u203a' });
    const button = (cls, op, ...kids) => el('button', { class: 'sk-row ' + cls, 'data-key': key(op), onclick: act(op) }, ...kids);

    switch (r.k) {
      case 'info': return null; // the aim cursor's words: only of use on the screen
      case 'open':
        return el('button', { class: 'sk-row', 'data-key': key('a'), onclick: () => { location.hash = r.to.join(','); } },
          name, value || (r.cur && el('span', { class: 'sk-value', text: 'In use' })), chevron());
      case 'pick': return button('', 'a', name, r.cur && el('span', { class: 'sk-value', text: 'In use' }));
      case 'switch': return button(r.on ? 'sk-on' : '', 'a', dot, name, el('span', { class: 'sk-switch' }));
      case 'step': {
        const input = el('input', { type: 'range', min: 0, max: 2, step: 1, value: 1, 'aria-label': r.t, 'data-key': key('a'), onclick: act('a') });
        input.addEventListener('input', () => {
          const d = Number(input.value) - 1;
          input.value = 1;
          if (d) ask({ row: i, id: r.id, op: d > 0 ? 'up' : 'down' }, true);
        });
        const bar = r.bar && el('span', { class: 'sk-bar' }, el('i', { style: `width:${Math.round(100 * r.bar[0] / r.bar[1])}%` }));
        const ends = r.low && el('span', { class: 'sk-ends' }, el('span', { text: r.low }), el('span', { text: r.high }));
        return el('div', { class: 'sk-row sk-step' }, name, value, bar, ends, input);
      }
      case 'body': {
        const part = (op, label, v) => button('', op, el('span', { text: label }), el('span', { class: 'sk-value', text: v }));
        return el('div', { class: 'sk-body' }, button(r.on ? 'sk-on' : '', 'a', dot, name, el('span', { class: 'sk-switch' })),
          part('skate', 'Skating', r.skate), part('walk', 'Walking', r.walk), part('fall', 'Falling', r.fall));
      }
      default: {
        const main = button(now.page === 1 && i === 0 ? 'sk-first' : '', 'a', name, value);
        return r.saved ? el('div', { class: 'sk-pair' }, main, button('', 'del', el('span', { text: 'Delete' }))) : main;
      }
    }
  }

  function show(page, keep) {
    const at = keep && document.querySelector('.pk-focus');
    const key = at && at.dataset.key;
    const top = window.scrollY;
    now = page;
    const list = el('div', { class: 'sk-list' });
    page.rows.forEach((r, i) => { const n = row(r, i); if (n) list.append(n); });
    const same = (key && list.querySelector(`[data-key="${key}"]`)) || list.querySelector('[data-key]');
    if (same) same.setAttribute('autofocus', '');
    screen.replaceChildren(el('header', { class: 'sv-header' }, el('h1', { class: 'sv-h2', text: page.title })), list);
    window.scrollTo(0, keep ? top : 0);
  }

  window.addEventListener('hashchange', () => ask());
  ask();
})();
