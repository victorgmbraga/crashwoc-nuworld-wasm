// The page's words. The game has its own languages.
const words = {
  en: {
    setupTitle: 'Your disc', play: 'Play', importDisc: 'Import disc…', replaceDisc: 'Import another disc…', linkDisc: 'Play without copying…',
    setupText: 'NuWorld needs your own copy of the PS2 game (USA v1.00 or v1.01, or PAL): an .iso, or a .bin with its .cue. ' +
      'The file is read on this device and never uploaded. Import makes a packed copy in the browser (340 to 390 MB): the file is not needed again. ' +
      'Play without copying takes no space, but the file has to stay on this device.',
    checking: 'Checking the disc', linked: (name) => `The game is read from ${name}, without a copy.`,
    linkedNow: 'The disc is ready. Keep the file where it is.',
    linkedAsk: 'The disc is ready. This browser cannot remember files: it asks for this one again each time you open the page.',
    pickAgain: (name) => `Pick ${name} again to play.`,
    dropCopy: 'Play from the file and remove the copy of the disc from this browser? Your saves stay.',
    unreadable: 'The disc file can no longer be read: it was moved or changed, or its drive is gone. Close the game and pick the file again.',
    importing: 'Importing the disc', cancel: 'Cancel', cancelled: 'Cancelled.', imported: 'The disc is ready.',
    data: 'Saves and data', dataText: 'Saves, settings and profiles are kept in this browser. Export them to keep a copy: ' +
      'the .zip has the same files as the desktop version\'s data folder.',
    usage: (used, quota, kept) => `${used} used of ${quota}. ${kept ? 'The browser keeps it until you remove it.' : 'The browser may clear it when space runs out: export your saves.'}`,
    exportData: 'Export data', importData: 'Import data…', importCard: 'Import PS2 save…', removeDisc: 'Remove the disc',
    removeSure: 'Remove the disc from this browser? Your file and your saves stay.', nothing: 'There is nothing to export yet.',
    restored: (n) => `${n} files restored.`, badZip: 'This .zip holds no NuWorld data.', cardDone: 'The save was imported.',
    controls: 'Controls', controlsText: 'Gamepads work too: press a button after connecting one. Everything can be changed in the game: Options, Controls.',
    keys: [['Move', 'W A S D / arrows'], ['Jump (✕)', 'Space'], ['Crouch (○)', 'C / K'], ['Spin (□)', 'E / J'], ['Mask, status (△)', 'F / I'], ['L1 / R1', 'Q / Left Shift'], ['Pause', 'Enter / Esc'], ['Select', 'Tab']],
    loading: 'Loading…', fullscreen: 'Full screen', quit: 'Close game', touch: 'Touch controls',
    lost: 'The browser took the graphics away. Waiting for them to come back…',
    source: 'source code', notices: 'third-party licences', original: 'original project',
    legal: 'An unofficial browser version of NuWorld. Not affiliated with or endorsed by the owners of Crash Bandicoot. No game data is included.',
    noWebgl: 'This browser has no WebGL 2. Turn on hardware acceleration or use a current Chrome, Edge, Firefox or Safari.',
    noWorkerWebgl: 'This browser does not allow WebGL 2 in a worker, which the game draws from. Use a current Chrome, Edge, Firefox, or Safari 17 or later.',
    noWasm: 'This browser is too old: it lacks WebAssembly threads, SIMD or exceptions.',
    noIsolation: 'The page is not cross-origin isolated, so the browser refuses threads. It must be served over HTTPS (or localhost) with the headers COOP: same-origin and COEP: require-corp.',
    noStorage: 'This browser window has no private file storage (a private window?). The disc could not be kept.',
    inUse: 'NuWorld is already open in another tab. Close it first.',
    noSpace: (need, have) => `Not enough browser storage: ${need} are needed and ${have} are free.`,
    noCue: 'Pick the .bin together with its .cue, or the .bin alone.',
    failed: 'Something went wrong:', stopped: 'The game stopped because of an error:', loadFailed: 'The program could not be loaded. Check the connection and reload the page.',
    memory: 'The device ran out of memory.',
    damaged: (n) => n === 1 ? 'One file of this disc image is damaged or was modified:' : `${n} files of this disc image are damaged or were modified:`,
    damagedHelp: 'The version of the game is right, but this copy is not. Copy the image again from where it came, or dump your disc again.',
  },
  pt: {
    setupTitle: 'Seu disco', play: 'Jogar', importDisc: 'Importar disco…', replaceDisc: 'Importar outro disco…', linkDisc: 'Jogar sem copiar…',
    setupText: 'O NuWorld precisa da sua própria cópia do jogo de PS2 (EUA v1.00 ou v1.01, ou PAL): um .iso, ou um .bin com o .cue. ' +
      'O arquivo é lido neste aparelho e nunca é enviado. Importar guarda uma cópia compactada no navegador (340 a 390 MB) e dispensa o arquivo. ' +
      'Jogar sem copiar não ocupa espaço, mas o arquivo precisa continuar neste aparelho.',
    checking: 'Conferindo o disco', linked: (name) => `O jogo é lido de ${name}, sem cópia.`,
    linkedNow: 'O disco está pronto. Deixe o arquivo onde ele está.',
    linkedAsk: 'O disco está pronto. Este navegador não consegue lembrar arquivos: ele pedirá este de novo a cada vez que você abrir a página.',
    pickAgain: (name) => `Escolha ${name} de novo para jogar.`,
    dropCopy: 'Jogar pelo arquivo e remover a cópia do disco deste navegador? Os saves ficam.',
    unreadable: 'O arquivo do disco não pode mais ser lido: ele foi movido ou alterado, ou a unidade foi desconectada. Feche o jogo e escolha o arquivo de novo.',
    importing: 'Importando o disco', cancel: 'Cancelar', cancelled: 'Cancelado.', imported: 'O disco está pronto.',
    data: 'Saves e dados', dataText: 'Saves, ajustes e perfis ficam neste navegador. Exporte para guardar uma cópia: ' +
      'o .zip tem os mesmos arquivos da pasta de dados da versão para computador.',
    usage: (used, quota, kept) => `${used} usados de ${quota}. ${kept ? 'O navegador mantém tudo até você remover.' : 'O navegador pode apagar tudo se faltar espaço: exporte seus saves.'}`,
    exportData: 'Exportar dados', importData: 'Importar dados…', importCard: 'Importar save de PS2…', removeDisc: 'Remover o disco',
    removeSure: 'Remover o disco deste navegador? Seu arquivo e seus saves ficam.', nothing: 'Ainda não há nada para exportar.',
    restored: (n) => `${n} arquivos restaurados.`, badZip: 'Este .zip não tem dados do NuWorld.', cardDone: 'O save foi importado.',
    controls: 'Controles', controlsText: 'Controles (gamepads) também funcionam: aperte um botão depois de conectar. Tudo pode ser trocado no jogo: Options, Controls.',
    keys: [['Mover', 'W A S D / setas'], ['Pular (✕)', 'Espaço'], ['Abaixar (○)', 'C / K'], ['Girar (□)', 'E / J'], ['Máscara, status (△)', 'F / I'], ['L1 / R1', 'Q / Shift esquerdo'], ['Pausa', 'Enter / Esc'], ['Select', 'Tab']],
    loading: 'Carregando…', fullscreen: 'Tela cheia', quit: 'Fechar jogo', touch: 'Controles de toque',
    lost: 'O navegador tomou a placa de vídeo. Esperando ela voltar…',
    source: 'código-fonte', notices: 'licenças de terceiros', original: 'projeto original',
    legal: 'Versão não oficial do NuWorld para navegador. Sem vínculo com os donos de Crash Bandicoot nem aprovação deles. Nenhum dado do jogo está incluído.',
    noWebgl: 'Este navegador não tem WebGL 2. Ative a aceleração de hardware ou use um Chrome, Edge, Firefox ou Safari atual.',
    noWorkerWebgl: 'Este navegador não permite WebGL 2 em um worker, de onde o jogo desenha. Use um Chrome, Edge ou Firefox atual, ou o Safari 17 ou mais novo.',
    noWasm: 'Este navegador é antigo demais: faltam threads, SIMD ou exceções de WebAssembly.',
    noIsolation: 'A página não está isolada de outras origens, então o navegador recusa threads. Ela precisa ser servida por HTTPS (ou localhost) com os cabeçalhos COOP: same-origin e COEP: require-corp.',
    noStorage: 'Esta janela do navegador não tem armazenamento privado de arquivos (janela anônima?). O disco não pôde ser guardado.',
    inUse: 'O NuWorld já está aberto em outra aba. Feche-a primeiro.',
    noSpace: (need, have) => `Falta armazenamento no navegador: são necessários ${need} e há ${have} livres.`,
    noCue: 'Escolha o .bin junto com o .cue, ou só o .bin.',
    failed: 'Algo deu errado:', stopped: 'O jogo parou por causa de um erro:', loadFailed: 'O programa não pôde ser carregado. Confira a conexão e recarregue a página.',
    memory: 'O aparelho ficou sem memória.',
    damaged: (n) => n === 1 ? 'Um arquivo desta imagem de disco está danificado ou foi modificado:' : `${n} arquivos desta imagem de disco estão danificados ou foram modificados:`,
    damagedHelp: 'A versão do jogo está certa, mas esta cópia não. Copie a imagem de novo de onde ela veio ou extraia seu disco outra vez.',
  },
};

export const language = (navigator.languages || [navigator.language]).map((l) => l.slice(0, 2)).find((l) => l in words) || 'en';
export const t = words[language];

export function translate(root) {
  document.documentElement.lang = language === 'pt' ? 'pt-BR' : language;
  for (const el of root.querySelectorAll('[data-t]')) {
    el.textContent = t[el.dataset.t];
  }
  document.getElementById('volume').setAttribute('aria-label', 'Volume');
}

export function size(bytes) {
  const mb = bytes / 1048576;
  return mb >= 1024 ? `${(mb / 1024).toFixed(1)} GB` : `${mb.toFixed(mb < 10 ? 1 : 0)} MB`;
}
