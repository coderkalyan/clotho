// srandom() seeds the random number generator only. It does not start a new
// cycle.
module t;
  class C;
    randc bit [9:0] x;
    constraint four { x < 4; }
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
      repeat (4) begin
        c.srandom(1);
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (seen != 4'b1111) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
