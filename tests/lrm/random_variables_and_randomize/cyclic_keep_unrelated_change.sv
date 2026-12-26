// A constraint change on one randc variable leaves the cycle of another alone.
module t;
  class C;
    randc bit [9:0] x, y;
    int limit;
    constraint on_x { x < 4; }
    constraint on_y { y < limit; }
  endclass

  C c;
  bit [3:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      seen = '0;
      for (int i = 0; i < 4; i++) begin
        c.limit = 3 + 2 * (i % 2);
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle of x", ok);
  end
endmodule
