'use strict';

// These fields are local to the phone. Clay and the live page share their
// values. The native app receives just the packed DialPrefs setting.
var commonDial = [
  { key: 'ClockFormat', bit: 5, label: 'Formato ora', choices: ['Come sul Pebble', '24 ore', '12 ore'] },
  { key: 'LeadingZero', bit: 7, label: 'Zero iniziale nelle ore', initial: true },
  { key: 'DateView', bit: 2, label: 'Data',
    choices: ['SAB 26 DIC', '26 DIC', 'SAB 26', '26/12', '12/26', 'Nascosta', 'SAB 26/12', '26.12.26'] },
  { key: 'DateLanguage', bit: 14, label: 'Lingua della data', choices: ['Italiano', 'Inglese'] },
  { key: 'BatteryView', bit: 0, label: 'Batteria sul quadrante',
    choices: ['Icona e percentuale', 'Solo icona', 'Solo percentuale', 'Nascosta'] },
  { key: 'LowPower', bit: 20, label: 'Nascondi i secondi al 20% o meno', initial: false,
    description: 'Si applica quando il Pebble è scollegato dal caricatore.' }
];
var dial = commonDial.concat([
  { key: 'Accent', bit: 8, label: 'Colore dei dettagli',
    choices: ['Menta', 'Bianco', 'Cielo', 'Ambra', 'Corallo', 'Lilla'] },
  { key: 'InfoView', bit: 11, label: 'Informazioni sul pet',
    choices: ['Automatiche', 'Preferisci i cuori', 'Solo avvisi', 'Nascoste'] },
  { key: 'DisconnectView', bit: 15, label: 'Connessione persa',
    choices: ['Ultimo aggiornamento', 'Solo icona', 'Nascondi'] },
  { key: 'QuietIcon', bit: 19, label: 'Icona della modalità silenziosa', initial: false },
  { key: 'PetVibration', bit: 13, label: 'Vibra quando il pet ti cerca', initial: true },
  { key: 'DisconnectVibe', bit: 17, label: 'Vibra alla disconnessione', initial: false },
  { key: 'HourlyVibe', bit: 18, label: 'Vibra a ogni ora', initial: false }
]);

function dialFields(modern) {
  return modern ? dial : commonDial;
}

function dialItem(field, value) {
  var item = { type: field.choices ? 'select' : 'toggle', messageKey: field.key,
    label: field.label, defaultValue: field.choices ? String(value) : value };
  if (field.description) item.description = field.description;
  if (field.choices) item.options = field.choices.map(function (label, i) {
    return { label: label, value: String(i) };
  });
  return item;
}

module.exports = function (settings, modern, light) {
  var sections = [
    { type: 'heading', defaultValue: 'Beeplet' },
    {
      type: 'section',
      items: [
        { type: 'heading', defaultValue: 'Quadrante' },
        {
          type: 'radiogroup', messageKey: 'Style', label: 'Quadrante',
          options: [{label:'Originale',value:'0'}, {label:'Studio',value:'1'}, {label:'Living World',value:'2'}],
          defaultValue: String(settings.Style),
          description: 'Stile Studio e Living World sono disponibili per Time 2 e Round 2.'
        },
        {
          type: 'radiogroup', messageKey: 'MotionMode', label: 'Movimento',
          defaultValue: String(settings.MotionMode),
          options: [
            { label: 'Automatico', value: '4' },
            { label: 'Al gesto del polso', value: '0' },
            { label: 'Alla luce', value: '3' },
            { label: 'Sempre in movimento', value: '1' },
            { label: 'Statico', value: '2' }
          ],
          description: 'Alla luce anima il quadrante per 4 secondi quando si accende la retroilluminazione su Time 2, Round 2 e 2 Duo. Sui modelli precedenti usa il gesto. Sempre in movimento consuma di più. Il sync resta al minuto.'
        },
        {type:'toggle',messageKey:'SecondLook',label:'Dettagli al gesto',defaultValue:settings.SecondLook},
        {type:'toggle',messageKey:'Agenda',label:'Prossimo appuntamento',defaultValue:settings.Agenda,
         description:'In Studio e Living World. Autorizza Calendario in Pebble. Il quadrante mostra il prossimo impegno. Al gesto leggi prima quello in corso e poi il prossimo. Scorrono solo i titoli lunghi.'},
        {type:'toggle',messageKey:'HideTitles',label:'Nascondi i titoli',defaultValue:settings.HideTitles},
        {type:'toggle',messageKey:'Temperature',label:'Temperatura nel paesaggio',defaultValue:settings.Temperature},
        {type:'toggle',messageKey:'Weather',label:'Meteo Pebble in Living World',defaultValue:settings.Weather,
         description:'Usa la prima località di Pebble con il permesso Posizione. Da 6 km/h alberi, nuvole, pioggia e neve seguono il vento. Da 20 km/h l’effetto aumenta.'},
        dialItem({
          key: 'Scene', label: 'Scena',
          choices: ['Automatica', 'Sereno', 'Poco nuvoloso', 'Coperto', 'Pioggia debole', 'Pioggia forte',
            'Neve debole', 'Neve forte', 'Pioggia e neve', 'Temporale', 'Nebbia'],
          description: 'Automatica segue il meteo se attivo. Temporali e nebbia compaiono solo se segnalati. Una scena fissa funziona anche senza meteo.'
        }, settings.Scene),
        {
          type: 'toggle', messageKey: 'SwapScreens', label: 'Tamagotchi in grande',
          defaultValue: settings.SwapScreens
        },
        {
          type: 'toggle', messageKey: 'UseSeconds', label: 'Mostra i secondi',
          description: 'Due cifre piccole a destra dei minuti. Il display si aggiorna ogni secondo.',
          defaultValue: settings.UseSeconds
        }
      ]
    },
    {
      type: 'section',
      items: [
        { type: 'heading', defaultValue: 'Collegamento a Beeplet' },
        { type: 'toggle', messageKey:'Dashboard', label:'Condividi con Dashboard',
          defaultValue:settings.Dashboard,
          description:'Permette a Dashboard e alle app compatibili di leggere nome e bisogni. Beeplet Care funziona anche con questa opzione spenta.' },
        {
          type: 'toggle', messageKey: 'PowerHistory', label: 'Storico batteria',
          defaultValue: settings.PowerHistory,
          description: 'A ogni sincronizzazione invia carica, modello, impostazioni e attività del quadrante al tuo server Beeplet. Lo storico resta associato al tuo ID per 7 giorni. Puoi interrompere l’invio in qualsiasi momento.'
        },
        {
          type: 'input', messageKey: 'APIServerUrl', label: 'Indirizzo del quadrante',
          defaultValue: settings.APIServerUrl,
          description: 'Copia l’indirizzo del server da TE4P e sostituisci /pebble con /watchface. Il collegamento vale anche per Beeplet Care. Lascia vuoto per scollegare entrambi.',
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
  if (!modern) {
    sections[1].items = sections[1].items.filter(function (item) {
      if (item.messageKey === 'MotionMode' && !light) {
        item.options = item.options.filter(function (mode) { return +mode.value < 3; });
        if (+item.defaultValue >= 3) item.defaultValue = '0';
        item.description = 'Sempre in movimento consuma di più. Il sync resta al minuto.';
      }
      return ['Style', 'SecondLook', 'Weather', 'Scene', 'Agenda', 'HideTitles', 'Temperature'].indexOf(item.messageKey) === -1;
    });
  }
  sections.splice(2, 0, {
    type: 'section',
    items: [{ type: 'heading', defaultValue: modern ? 'Aspetto e avvisi' : 'Ora, data e batteria' }].concat(
      dialFields(modern).map(function (field) { return dialItem(field, settings[field.key]); }))
  });
  return sections;
};

module.exports.dialFields = dialFields;
