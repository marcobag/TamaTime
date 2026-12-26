'use strict';

module.exports = function (settings) {
  return [
    { type: 'heading', defaultValue: 'TamaTime Link' },
    {
      type: 'section',
      items: [
        { type: 'heading', defaultValue: 'Quadrante' },
        {
          type: 'radiogroup', messageKey: 'Style', label: 'Quadrante',
          options: [{label:'Original',value:'0'}, {label:'Studio',value:'1'}, {label:'Living World',value:'2'}],
          defaultValue: String(settings.Style),
          description: 'Stile Studio e Living World sono disponibili per Time 2 e Round 2.'
        },
        {
          type: 'radiogroup', messageKey: 'MotionMode', label: 'Movimento',
          defaultValue: String(settings.MotionMode),
          options: [
            { label: 'Automatica', value: '4' },
            { label: 'Al gesto del polso', value: '0' },
            { label: 'Alla luce', value: '3' },
            { label: 'Sempre in movimento', value: '1' },
            { label: 'Statico', value: '2' }
          ],
          description: 'Alla luce anima il quadrante per 4 secondi quando si accende la retroilluminazione su Time 2, Round 2 e 2 Duo. Sui modelli precedenti usa il gesto. Sempre in movimento consuma di più. Il sync resta al minuto.'
        },
        {type:'toggle',messageKey:'SecondLook',label:'Secondo sguardo',defaultValue:settings.SecondLook},
        {type:'toggle',messageKey:'Weather',label:'Meteo Pebble in Living World',defaultValue:settings.Weather},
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
          type: 'toggle', messageKey: 'PowerHistory', label: 'Storico batteria',
          defaultValue: settings.PowerHistory,
          description: 'A ogni sincronizzazione invia carica, modello, impostazioni e attività del quadrante al tuo server Tama Link. Lo storico resta associato al tuo ID per 7 giorni. Puoi interrompere l’invio in qualsiasi momento.'
        },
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
