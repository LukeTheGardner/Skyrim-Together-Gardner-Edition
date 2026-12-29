import { Provider } from '@angular/core';

export const environment = {
  production: true,
  game: true,
  urlProtocol: 'https',
  url: '127.0.0.1',
  overwriteVersion: "",
  chatMessageLengthLimit: 512,
  nbReconnectionAttempts: 5,

  providers: [] as Provider[],
};
