// A randc variable of a 4-state type takes only 2-state values.
module t;
  class C;
    randc logic [3:0] x;
    constraint nonzero { x != 0; }
  endclass

  C c;
  bit [15:0] seen;
  bit known = 1;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (10) begin
      seen = '0;
      repeat (15) begin
        void'(c.randomize());
        if ($isunknown(c.x)) known = 0;
        else seen[c.x] = 1;
      end
      if (seen != 16'hfffe) ok = 0;
    end
    verdict("2-state", known);
    verdict("cycle", ok);
  end
endmodule
