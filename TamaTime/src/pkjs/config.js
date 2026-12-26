'use strict';

module.exports = function (settings) {
  return [
    { type: 'heading', defaultValue: 'TamaTime Link' },
    {
      type: 'section',
      items: [
        { type: 'heading', defaultValue: 'Quadrante' },
        {
          type: 'radiogroup', messageKey: 'MotionMode', label: 'Movimento',
          defaultValue: String(settings.MotionMode),
          options: [
            { label: 'Al gesto del polso', value: '0' },
            { label: 'Sempre in movimento', value: '1' },
            { label: 'Statico', value: '2' }
          ],
          description: 'Un colpetto o una rotazione del polso avvia una breve passeggiata. Il movimento continuo consuma più batteria. Il quadrante si aggiorna una volta al minuto in tutte le modalità.'
        },
        {
          type: 'toggle', messageKey: 'SwapScreens', label: 'Tamagotchi in grande',
          defaultValue: settings.SwapScreens
        },
        {
          type: 'toggle', messageKey: 'UseSeconds', label: 'Mostra i secondi',
          defaultValue: settings.UseSeconds
        }
      ]
    },
    {
      type: 'section',
      items: [
        { type: 'heading', defaultValue: 'Collegamento a Tama Link' },
        {
          type: 'input', messageKey: 'APIServerUrl', label: 'Indirizzo del quadrante',
          defaultValue: settings.APIServerUrl,
          description: 'Copia l’indirizzo del server da TE4P e sostituisci /pebble con /watchface. Lascia vuoto per scollegare il quadrante.',
          attributes: {
            type: 'url', placeholder: 'https://esempio.it/tama-link/watchface',
            pattern: 'https?://.+/watchface/?', title: 'Usa un indirizzo che termini con /watchface',
            autocorrect: 'off', autocapitalize: 'none', spellcheck: 'false', maxlength: 512
          }
        },
        {
          type: 'input', messageKey: 'PebbleID', label: 'x-pebble-id',
          defaultValue: '',
          description: settings.PebbleID
            ? 'ID salvato. Per cambiarlo o collegare un altro server, incolla qui l’ID di TE4P.'
            : 'Copia x-pebble-id dalle impostazioni di TE4P sul telefono.',
          attributes: {
            type: 'password', placeholder: settings.PebbleID ? 'ID salvato' : 'Incolla l’ID',
            autocomplete: 'off', autocorrect: 'off', autocapitalize: 'none', maxlength: 512
          }
        }
      ]
    },
    { type: 'submit', defaultValue: 'Salva' }
  ];
};
