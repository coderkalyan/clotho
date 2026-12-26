// A change in a constraint that contains a rand variable does not restart the
// cycle of the randc variable in it.
module t;
  class C;
    rand bit [3:0] x;
    randc bit [1:0] y;
    int k;
    constraint link { x >= y + k; }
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
        c.k = 5 * (i % 2);
        void'(c.randomize());
        seen[c.y] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle of y", ok);
  end
endmodule
