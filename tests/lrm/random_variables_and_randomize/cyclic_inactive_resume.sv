// Calls made while a randc variable is inactive do not use up values. The cycle
// continues when the variable is active again.
module t;
  class C;
    randc bit [9:0] y;
    constraint four { y < 4; }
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
      seen = '0;
      repeat (2) begin
        void'(c.randomize());
        seen[c.y] = 1;
      end
      c.y.rand_mode(0);
      repeat (3) void'(c.randomize());
      c.y.rand_mode(1);
      repeat (2) begin
        void'(c.randomize());
        seen[c.y] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
