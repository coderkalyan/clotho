// A constraint that leaves 65536 values of a 32-bit randc variable:
// no value repeats within the cycle.
module t;
  class C;
    randc bit [31:0] x;
    constraint low_half { x[15:0] == 16'h1234; }
  endclass

  C c;
  bit [65535:0] seen;
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (2000) begin
      if (!c.randomize()) ok = 0;
      if (seen[c.x[31:16]]) ok = 0;
      seen[c.x[31:16]] = 1;
    end
    verdict("no repeat", ok);
  end
endmodule
