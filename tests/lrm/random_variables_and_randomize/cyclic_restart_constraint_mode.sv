// Switching a constraint on or off with constraint_mode starts a new cycle.
module t;
  class C;
    randc bit [9:0] x;
    constraint four { x < 4; }
    constraint not3 { x != 3; }
  endclass

  C c;
  bit [3:0] seen;
  bit on_ok = 1, off_ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (50) begin
      c = new;
      c.not3.constraint_mode(0);
      void'(c.randomize());

      c.not3.constraint_mode(1);
      seen = '0;
      repeat (3) begin
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (seen != 4'b0111) on_ok = 0;

      // Leave a cycle unfinished before switching the constraint off.
      void'(c.randomize());
      c.not3.constraint_mode(0);
      seen = '0;
      repeat (4) begin
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (seen != 4'b1111) off_ok = 0;
    end
    verdict("switched on", on_ok);
    verdict("switched off", off_ok);
  end
endmodule
