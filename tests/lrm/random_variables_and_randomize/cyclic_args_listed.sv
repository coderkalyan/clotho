// A randc variable named as an argument of randomize() stays random-cyclic and
// uses the same cycle as calls without arguments.
module t;
  class C;
    randc bit [9:0] y;
    rand bit [3:0] x;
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
    c = new;
    repeat (50) begin
      seen = '0;
      repeat (2) begin
        void'(c.randomize());
        seen[c.y] = 1;
        void'(c.randomize(y));
        seen[c.y] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle of y", ok);
  end
endmodule
