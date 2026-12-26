// A call that fails because no value is permitted has seen a constraint
// change, so the cycle starts again when the constraint is restored.
module t;
  class C;
    randc bit [9:0] x;
    int limit;
    constraint below { x < limit; }
  endclass

  C c;
  bit [3:0] seen;
  bit fails = 1, ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (50) begin
      c = new;
      c.limit = 4;
      repeat (2) void'(c.randomize());
      c.limit = 0;
      if (c.randomize() != 0) fails = 0;
      c.limit = 4;
      seen = '0;
      repeat (4) begin
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("call fails", fails);
    verdict("new cycle", ok);
  end
endmodule
