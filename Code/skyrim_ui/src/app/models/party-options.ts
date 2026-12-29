/** What this player has switched on for the party. */
export interface PartyOptions {
  /** Shares their place and their map marker. */
  map: boolean;

  /** Lets the talks of others take their quests further. */
  steps: boolean;

  /** Also the talks of friends who are far away. */
  anywhere: boolean;
}
