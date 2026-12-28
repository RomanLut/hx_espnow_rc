const nav = document.querySelector('nav');
const menu = nav.querySelector('.menu');
function toggleMenu(open) {
  nav.classList.toggle('open', open);
  menu.setAttribute('aria-expanded', open);
}
nav.addEventListener('click', e => toggleMenu(menu.contains(e.target) && !nav.classList.contains('open')));
document.addEventListener('keydown', e => { if (e.key === 'Escape') toggleMenu(false) });

document.querySelector('video').autoplay = !matchMedia('(prefers-reduced-motion: reduce)').matches;
