'use strict';

module.exports = function (settings) {
  return [
    { type: 'heading', defaultValue: 'Beeplet Care' },
    { type: 'section', items: [
      { type: 'heading', defaultValue: 'Cure rapide' },
      { type: 'text', defaultValue: 'Copia le impostazioni del quadrante Beeplet. Seleziona una cura sul Pebble e conferma con il tasto centrale. Indietro annulla la scelta prima della conferma.' },
      {
        type: 'input', messageKey: 'APIServerUrl', label: 'Indirizzo del quadrante',
        defaultValue: settings.APIServerUrl,
        description: 'Usa il percorso /watchface. Lascia vuoto per scollegare Beeplet Care.',
        attributes: {
          type: 'url', placeholder: 'https://esempio.it/tama-link/watchface',
          pattern: 'https?://.+/watchface/?', title: 'Usa un indirizzo che termini con /watchface',
          autocorrect: 'off', autocapitalize: 'none', spellcheck: 'false', maxlength: 512
        }
      },
      {
        type: 'input', messageKey: 'PebbleID', label: 'x-pebble-id', defaultValue: '',
        description: settings.PebbleID ? 'ID salvato. Reinseriscilo solo se cambi ID o server.'
          : 'Copia lo stesso ID privato di TE4P.',
        attributes: {
          type: 'password', placeholder: settings.PebbleID ? 'ID salvato' : 'Incolla l’ID',
          autocomplete: 'off', autocorrect: 'off', autocapitalize: 'none', maxlength: 512
        }
      },
      { type: 'text', defaultValue: 'Dal Pebble scegli Settings → Quick Launch e assegna Beeplet Care a un pulsante. Per aprire il gioco completo da Beeplet Care installa TE4P e autorizza l’avvio delle app. In alternativa assegna TE4P a un altro pulsante.' }
    ] },
    { type: 'submit', defaultValue: 'Salva' }
  ];
};
