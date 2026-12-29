import { Injectable } from '@angular/core';
import { Observable, of } from 'rxjs';
import { GeoLocation } from '../models/geo-location';
import { Server } from '../models/server';

@Injectable({ providedIn: 'root' })
export class ServerListService {
  // Server discovery and GeoIP are unavailable in an offline lab.
  public getServerList(): Observable<Server[]> {
    return of([]);
  }

  public getInformationForIp(_ip: string): Observable<GeoLocation> {
    return of({ countryCode: '', continent: '', country: '' });
  }
}
