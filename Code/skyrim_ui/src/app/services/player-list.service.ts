import { Injectable, OnDestroy } from '@angular/core';
import { TranslocoService } from '@ngneat/transloco';
import { BehaviorSubject, Subscription } from 'rxjs';
import { Player } from '../models/player';
import { PlayerList } from '../models/player-list';
import { View } from '../models/view.enum';
import { UiRepository } from '../store/ui.repository';
import { ClientService } from './client.service';
import { PopupNotificationService } from './popup-notification.service';

@Injectable({
  providedIn: 'root',
})
export class PlayerListService implements OnDestroy {
  public playerList = new BehaviorSubject<PlayerList | undefined>(undefined);

  private debugSubscription: Subscription;
  private connectionSubscription: Subscription;
  private playerConnectedSubscription: Subscription;
  private playerDisconnectedSubscription: Subscription;
  private memberKickedSubscription: Subscription;
  private cellSubscription: Subscription;
  private partyInviteReceivedSubscription: Subscription;

  private isConnect = false;
  private readonly incoming = new Map<number, ReturnType<typeof setTimeout>>();
  private readonly outgoing = new Map<number, ReturnType<typeof setTimeout>>();
  private readonly partyChanges = new Subscription();

  constructor(
    private readonly clientService: ClientService,
    private readonly popupNotificationService: PopupNotificationService,
    private readonly uiRepository: UiRepository,
    private readonly translocoService: TranslocoService,
  ) {
    this.onDebug();
    this.onConnectionStateChanged();
    this.onPlayerConnected();
    this.onPlayerDisconnected();
    this.onMemberKicked();
    this.onCellChange();
    this.onPartyInviteReceived();
    this.partyChanges.add(this.clientService.partyInfoChange.subscribe(info => {
      if (info.playerIds.length > 1) {
        this.clearReceived();
      }
    }));
    this.partyChanges.add(this.clientService.partyLeftChange.subscribe(() => this.resetInvites()));
  }

  ngOnDestroy() {
    this.debugSubscription.unsubscribe();
    this.connectionSubscription.unsubscribe();
    this.playerConnectedSubscription.unsubscribe();
    this.playerDisconnectedSubscription.unsubscribe();
    this.cellSubscription.unsubscribe();
    this.partyInviteReceivedSubscription.unsubscribe();
    this.memberKickedSubscription.unsubscribe();
    this.partyChanges.unsubscribe();
    this.resetInvites();
  }

  private onDebug() {
    this.debugSubscription = this.clientService.debugChange.subscribe(() => {
      console.log(this.playerList);
    });
  }

  private onConnectionStateChanged() {
    this.connectionSubscription =
      this.clientService.connectionStateChange.subscribe((connect: boolean) => {
        if (this.isConnect == connect) {
          return;
        }
        this.resetInvites();
        this.isConnect = connect;
        this.playerList.next(undefined);

        this.updatePlayerList();
      });
  }

  private onPlayerConnected() {
    this.playerConnectedSubscription =
      this.clientService.playerConnectedChange.subscribe((player: Player) => {
        const playerList = this.getPlayerList();

        if (playerList) {
          if (!this.getPlayerById(player.id)) {
            playerList.players.push(player);
          }
          this.showReceived(player.id);
          this.playerList.next(playerList);
        }
      });
  }

  private onPlayerDisconnected() {
    this.playerDisconnectedSubscription =
      this.clientService.playerDisconnectedChange.subscribe(
        (playerDisco: Player) => {
          const playerList = this.getPlayerList();

          if (playerList) {
            this.forget(playerDisco.id);
            playerList.players = playerList.players.filter(
              player => player.id !== playerDisco.id,
            );

            this.playerList.next(playerList);
          }
        },
      );
  }

  private onMemberKicked() {
    this.memberKickedSubscription =
      this.clientService.memberKickedChange.subscribe((playerId: number) => {
        const playerList = this.getPlayerList();
        const player = playerList.players.find(entry => entry.id === playerId);
        if (player) {
          this.forget(playerId);
          player.hasBeenInvited = false;
          player.hasInvitedLocalPlayer = false;
          this.updatePlayerList();
        }
      });
  }

  private onCellChange() {
    this.cellSubscription = this.clientService.cellChange.subscribe(
      (player: Player) => {
        const playerList = this.getPlayerList();

        if (playerList) {
          const p = this.getPlayerById(player.id);
          if (p) {
            p.cellName = player.cellName;
          }
        }
      },
    );
  }

  private forget(id: number) {
    for (const timers of [this.incoming, this.outgoing]) {
      clearTimeout(timers.get(id));
      timers.delete(id);
    }
  }

  private clearReceived() {
    for (const [id, timer] of this.incoming) {
      clearTimeout(timer);
      const player = this.getPlayerById(id);
      if (player) {
        player.hasInvitedLocalPlayer = false;
      }
    }
    this.incoming.clear();
    this.updatePlayerList();
  }

  private resetInvites() {
    this.clearReceived();
    this.outgoing.forEach(timer => clearTimeout(timer));
    this.outgoing.clear();
    for (const player of this.playerList.getValue()?.players ?? []) {
      player.hasBeenInvited = false;
    }
    this.updatePlayerList();
  }

  private showReceived(id: number) {
    const timer = this.incoming.get(id);
    const player = this.getPlayerById(id);
    if (timer === undefined || !player || player.hasInvitedLocalPlayer) {
      return;
    }
    player.hasInvitedLocalPlayer = true;
    this.updatePlayerList();
    this.popupNotificationService.addPartyInvite(player.name, () => {
      // An old popup may not consent to a newer invitation.
      if (this.incoming.get(id) === timer) {
        this.acceptPartyInvite(id);
      }
    });
  }

  private onPartyInviteReceived() {
    this.partyInviteReceivedSubscription =
      this.clientService.partyInviteReceivedChange.subscribe((id: number) => {
        clearTimeout(this.incoming.get(id));
        const player = this.getPlayerById(id);
        if (player) {
          player.hasInvitedLocalPlayer = false;
        }
        // The invite can arrive before the roster after reconnect. Keep
        // only its id until the roster arrives. Native code owns expiry.
        this.incoming.set(id, setTimeout(() => {
          this.incoming.delete(id);
          const current = this.getPlayerById(id);
          if (current) {
            current.hasInvitedLocalPlayer = false;
            this.updatePlayerList();
          }
        }, 60000));
        this.showReceived(id);
      });
  }

  public getLocalPlayer(): Player {
    let localPlayerId = this.clientService.localPlayerId;
    return this.getPlayerById(localPlayerId);
  }

  public getPlayerList() {
    return this.createPlayerList(this.playerList.getValue());
  }

  public getListLength(): number {
    return this.getPlayerList() ? this.getPlayerList().players.length : 0;
  }

  private createPlayerList(playerList: PlayerList | undefined) {
    if (!playerList) {
      playerList = new PlayerList();
      this.playerList.next(playerList);
    }
    return this.playerList.getValue();
  }

  public updatePlayerList() {
    this.playerList.next(this.playerList.getValue());
  }

  public sendPartyInvite(inviteeId: number) {
    const player = this.getPlayerById(inviteeId);
    if (!player || player.hasBeenInvited) {
      return;
    }
    player.hasBeenInvited = true;
    clearTimeout(this.outgoing.get(inviteeId));
    this.outgoing.set(inviteeId, setTimeout(() => {
      this.outgoing.delete(inviteeId);
      if (this.getPlayerById(inviteeId) === player) {
        player.hasBeenInvited = false;
        this.updatePlayerList();
      }
    }, 5000));
    this.updatePlayerList();
    this.clientService.createPartyInvite(inviteeId);
  }

  public acceptPartyInvite(inviterId: number) {
    const player = this.getPlayerById(inviterId);
    if (!player || !this.incoming.has(inviterId)) {
      return;
    }
    clearTimeout(this.incoming.get(inviterId));
    this.incoming.delete(inviterId);
    player.hasInvitedLocalPlayer = false;
    this.clientService.acceptPartyInvite(inviterId);
    this.updatePlayerList();
  }

  public getPlayerById(playerId: number): Player {
    return this.getPlayerList().players.find(player => player.id === playerId);
  }

  public resetHasBeenInvitedFlags() {
    const playerList = this.getPlayerList();

    if (playerList) {
      for (const player of playerList.players) {
        player.hasBeenInvited = false;
      }

      this.updatePlayerList();
    }
  }
}
