Warsong Jump Log for WoW Forever

Extract the WarsongJumpLog folder into _forever_\Interface\AddOns.
You should have AddOns\WarsongJumpLog\WarsongJumpLog.toc.
Start the game, or use /reload when updating an already loaded copy.

Practice one uphill hop at a time

1. Type /wsglog coach and jump from your usual spot. Blue shows air time.
   Green flashes when the game stops reporting you as airborne.
2. Jump again. Ground gap shows how long you were down between hops.
   Try changing one thing at a time, such as how soon you jump again.
3. After a good hop, type /wsglog mark before doing another jump.
   Repeat that same hop. Amber starts about 120 ms before the marked
   air time ends. It helps you anticipate the next contact.
4. To practice with a friend, give them your target in milliseconds.
   For example, if yours reads 430 ms, they can turn on the coach and
   type /wsglog target 430. Each ledge can have a different air time.

/wsglog sound   Toggle a click on landing, or at the amber cue if set.
/wsglog clear   Remove the target and keep the coach running.
/wsglog coach   Turn the coach off and reset its settings.

The coach resets on leaving the world. It never presses jump for you.
These are frame-based estimates. Drops also count, brief contacts can
be missed, and green cannot tell you whether you caught a ledge.

Optional recording in a battleground

/wsglog check       Check what the game lets the addon read.
/wsglog start hgy   Record up to 60 seconds. Replace hgy with a label.
/wsglog stop        Save and show the timings. The coach stays on.
/wsglog last        Review the most recent recording.
/wsglog discard     Stop recording without saving.

The last ten recordings stay on your character. When the game hides
position, speed or facing, those fields stay empty.
