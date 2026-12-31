/** The title of a book and how many of it stand there. */
export type ShelfBooks = [title: string, count: number];

/** The name of a home and its shelves. */
export type ShelfHome = [name: string, shelves: ShelfBooks[][]];

/** What a friend has on the shelves at home. */
export interface FriendShelves {
  playerId: number;

  /** Only those where the friend has been since they loaded their game. */
  homes: ShelfHome[];

  /** Books that this game doesn't know. */
  missing: number;
}
