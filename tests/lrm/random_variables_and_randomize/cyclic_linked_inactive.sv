// An inactive randc partner is a state variable: a new value of it changes the
// constraint on x and starts a new cycle of x.
module t;
  class C;
    randc bit [1:0] x, y;
    constraint differ { x != y; }
  endclass

  C c;
  bit [3:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (50) begin
      c = new;
      c.y.rand_mode(0);
      c.y = 0;
      void'(c.randomize());
      c.y = 1;
      seen = '0;
      repeat (3) begin
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (seen != 4'b1101) ok = 0;
    end
    verdict("cycle of x", ok);
  end
endmodule
