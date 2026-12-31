import {
  ChangeDetectionStrategy,
  ChangeDetectorRef,
  Component,
  OnDestroy,
} from '@angular/core';
import { combineLatest } from 'rxjs';
import { map } from 'rxjs/operators';
import { Player } from 'src/app/models/player';
import { ChatService, MessageTypes } from 'src/app/services/chat.service';
import { ClientService } from 'src/app/services/client.service';
import { GroupService } from 'src/app/services/group.service';
import { PlayerListService } from 'src/app/services/player-list.service';
import { Sound, SoundService } from 'src/app/services/sound.service';
import { UiRepository } from 'src/app/store/ui.repository';

/** How long a button waits for the second press, in milliseconds. */
const SURE_TIME = 4000;
/** A second press that comes sooner is still part of a double-click. */
const DOUBLE_CLICK = 400;
/** What the way to a friend costs. The game takes it, see kFare in Travel.h. */
const TRAVEL_FARE = 200;

@Component({
  selector: 'app-party-menu',
  templateUrl: './party-menu.component.html',
  styleUrls: ['./party-menu.component.scss'],
  changeDetection: ChangeDetectionStrategy.OnPush,
})
export class PartyMenuComponent implements OnDestroy {
  readonly fare = TRAVEL_FARE;
  showRules = false;
  /** The button that has been pressed once and asks again. */
  sure: string | undefined;
  private sureTimer: ReturnType<typeof setTimeout>;
  private askedAt = 0;
  /** The switch that was pressed last */
  private switched: string | undefined;
  private switchedAt = 0;

  view$ = combineLatest([
    this.playerListService.playerList,
    this.groupService.group,
    this.clientService.partyOptionsChange,
  ]).pipe(
    map(([list, group, options]) => {
      const players = list?.players ?? [];
      const inParty = !!group?.isEnabled;
      const owner = inParty ? group.owner : undefined;
      const isMember = (player: Player) =>
        inParty && group.members.includes(player.id);
      const byName = (a: Player, b: Player) => a.name.localeCompare(b.name);
      return {
        inParty,
        owner,
        leads: inParty && owner === this.clientService.localPlayerId,
        leader: players.find(player => player.id === owner)?.name ?? '',
        members: players
          .filter(isMember)
          .sort(
            (a, b) =>
              Number(b.id === owner) - Number(a.id === owner) || byName(a, b),
          ),
        invitations: players.filter(
          player => player.hasInvitedLocalPlayer && !isMember(player),
        ),
        others: players
          .filter(player => !player.hasInvitedLocalPlayer && !isMember(player))
          .sort(byName),
        options,
      };
    }),
  );

  constructor(
    private readonly groupService: GroupService,
    private readonly playerListService: PlayerListService,
    private readonly clientService: ClientService,
    private readonly chatService: ChatService,
    private readonly soundService: SoundService,
    private readonly changes: ChangeDetectorRef,
    private readonly uiRepository: UiRepository,
  ) {}

  ngOnDestroy() {
    clearTimeout(this.sureTimer);
  }

  readonly byId = (_: number, player: Player) => player.id;

  /** What cannot be taken back with the next press asks once more. */
  public press(button: string, action: (id: number) => void, id?: number) {
    if (this.sure === button && Date.now() - this.askedAt < DOUBLE_CLICK) {
      return;
    }
    clearTimeout(this.sureTimer);
    if (this.sure === button) {
      this.sure = undefined;
      action(id);
      return;
    }
    this.sure = button;
    this.askedAt = Date.now();
    this.soundService.play(Sound.Focus);
    this.sureTimer = setTimeout(() => {
      this.sure = undefined;
      this.changes.markForCheck();
    }, SURE_TIME);
  }

  readonly leave = () => this.groupService.leave();
  readonly kick = (id: number) => this.groupService.kick(id);
  readonly makeLeader = (id: number) => this.groupService.changeLeader(id);

  /** Whoever has no party yet founds one with the first invitation. */
  public invite(id: number) {
    if (!this.groupService.isPartyEnabled()) {
      this.clientService.launchParty();
    }
    this.soundService.play(Sound.Ok);
    this.playerListService.sendPartyInvite(id);
  }

  public accept(id: number) {
    this.soundService.play(Sound.Ok);
    this.playerListService.acceptPartyInvite(id);
  }

  public travel(id: number) {
    this.soundService.play(Sound.Ok);
    this.clientService.teleportToPlayer(id);
  }

  /** The books on the shelves in the homes of a friend */
  public books(friend: Player) {
    this.soundService.play(Sound.Focus);
    this.uiRepository.openShelvesView(friend.id, friend.name);
  }

  public switchMap(on: boolean) {
    this.command(on, on ? '/map off' : '/map on');
  }

  public switchSteps(on: boolean) {
    this.command(on, '/queststeps');
  }

  /** Whoever has the other switch off gets both with this one. */
  public switchAnywhere(on: boolean) {
    this.command(on, '/questsanywhere');
  }

  /** The game answers in the chat and tells the menu what is on now. The second half of a double-click would undo the first. */
  private command(on: boolean, command: string) {
    const [button] = command.split(' ');
    const again =
      this.switched === button && Date.now() - this.switchedAt < DOUBLE_CLICK;
    this.switched = button;
    this.switchedAt = Date.now();
    if (again) {
      return;
    }
    this.soundService.play(on ? Sound.Uncheck : Sound.Check);
    this.chatService.sendMessage(MessageTypes.SYSTEM_MESSAGE, command);
  }
}
