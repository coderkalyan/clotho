// An inline constraint starts a new cycle, and so does the next call
// without it.
module t;
  class C;
    randc bit [9:0] x;
    constraint four { x < 4; }
  endclass

  C c;
  bit [3:0] seen;
  bit with_ok = 1, without_ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (50) begin
      c = new;
      void'(c.randomize());

      seen = '0;
      repeat (3) begin
        void'(c.randomize() with { x != 3; });
        seen[c.x] = 1;
      end
      if (seen != 4'b0111) with_ok = 0;

      // Leave a cycle unfinished before dropping the inline constraint.
      void'(c.randomize() with { x != 3; });
      seen = '0;
      repeat (4) begin
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (seen != 4'b1111) without_ok = 0;
    end
    verdict("inline added", with_ok);
    verdict("inline dropped", without_ok);
  end
endmodule
