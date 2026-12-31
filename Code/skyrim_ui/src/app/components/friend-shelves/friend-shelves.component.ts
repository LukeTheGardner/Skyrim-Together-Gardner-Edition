import {
  ChangeDetectionStrategy,
  ChangeDetectorRef,
  Component,
  EventEmitter,
  HostListener,
  OnDestroy,
  OnInit,
  Output,
} from '@angular/core';
import { Subscription } from 'rxjs';
import { FriendShelves } from 'src/app/models/friend-shelves';
import { ClientService } from 'src/app/services/client.service';
import { Sound, SoundService } from 'src/app/services/sound.service';
import { UiRepository } from 'src/app/store/ui.repository';

/** How long a friend's game has for its answer, in milliseconds. */
const ANSWER_TIME = 5000;

type State = 'WAITING' | 'SILENT' | 'AWAY' | 'EMPTY' | 'BOOKS';

@Component({
  selector: 'app-friend-shelves',
  templateUrl: './friend-shelves.component.html',
  styleUrls: ['./friend-shelves.component.scss'],
  changeDetection: ChangeDetectionStrategy.OnPush,
})
export class FriendShelvesComponent implements OnInit, OnDestroy {
  @Output() public done = new EventEmitter<void>();

  readonly friend = this.uiRepository.getShelvesOf();
  state: State = 'WAITING';
  /** Without the homes and shelves that hold nothing. */
  homes: FriendShelves['homes'] = [];
  missing = 0;

  private answer: Subscription | undefined;
  private timer: ReturnType<typeof setTimeout>;

  constructor(
    private readonly clientService: ClientService,
    private readonly uiRepository: UiRepository,
    private readonly soundService: SoundService,
    private readonly changes: ChangeDetectorRef,
  ) {}

  ngOnInit() {
    // An answer that comes too late is still an answer.
    this.answer = this.clientService.shelvesChange.subscribe(shelves => {
      if (shelves.playerId === this.friend?.id) {
        this.show(shelves);
      }
    });
    this.timer = setTimeout(() => {
      this.state = 'SILENT';
      this.changes.markForCheck();
    }, ANSWER_TIME);
    if (this.friend) {
      this.clientService.requestShelves(this.friend.id);
    }
  }

  ngOnDestroy() {
    clearTimeout(this.timer);
    this.answer?.unsubscribe();
  }

  close() {
    this.done.next();
    this.soundService.play(Sound.Ok);
  }

  @HostListener('window:keydown.escape', ['$event'])
  // @ts-ignore
  private activate(event: KeyboardEvent): void {
    this.close();
    event.stopPropagation();
    event.preventDefault();
  }

  private show({ homes, missing }: FriendShelves) {
    clearTimeout(this.timer);
    this.missing = missing;
    this.homes = homes
      .map(([name, shelves]): FriendShelves['homes'][number] => [
        name,
        shelves.filter(books => books.length),
      ])
      .filter(([, shelves]) => shelves.length);
    this.state = !homes.length
      ? 'AWAY'
      : this.homes.length || missing
      ? 'BOOKS'
      : 'EMPTY';
    this.changes.markForCheck();
  }
}
