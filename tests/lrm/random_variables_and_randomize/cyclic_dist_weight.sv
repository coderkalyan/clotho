// A randc variable may be a dist weight. The value chosen for y in the same
// call is the weight: x is never 0 when y is 0.
module t;
  class C;
    rand bit x;
    randc bit [1:0] y;
    constraint weights { x dist { 0 := y, 1 := 1 }; }
  endclass

  C c;
  bit [3:0] seen;
  bit zero_ok = 1, zero_seen, ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      seen = '0;
      repeat (4) begin
        void'(c.randomize());
        if (c.y == 0 && c.x == 0) zero_ok = 0;
        if (c.y != 0 && c.x == 0) zero_seen = 1;
        seen[c.y] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("weight 0", zero_ok);
    verdict("other weights", zero_seen);
    verdict("cycle of y", ok);
  end
endmodule
