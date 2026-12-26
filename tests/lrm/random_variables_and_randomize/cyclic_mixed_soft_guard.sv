// A randc variable may be the condition of a soft constraint on a rand
// variable. The soft constraint holds whenever the condition is true.
module t;
  class C;
    randc bit mode;
    rand bit [3:0] y;
    constraint deflt { mode -> soft y == 5; }
  endclass

  C c;
  bit [1:0] seen;
  bit cycle_ok = 1, soft_ok = 1;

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
        seen[c.mode] = 1;
        if (c.mode && c.y != 5) soft_ok = 0;
      end
      if (seen != 2'b11) cycle_ok = 0;
    end
    verdict("cycle of mode", cycle_ok);
    verdict("soft constraint", soft_ok);
  end
endmodule
