// A 9-bit randc variable takes each of its 512 values once per cycle.
module t;
  class C;
    randc bit [8:0] x;
  endclass

  C c;
  bit [511:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (2) begin
      seen = '0;
      repeat (512) begin
        void'(c.randomize());
        seen[c.x] = 1;
      end
      if (seen != '1) ok = 0;
    end
    verdict("cycle", ok);
  end
endmodule
