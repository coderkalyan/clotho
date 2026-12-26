// A 16-bit randc variable does not repeat a value within its cycle.
// Independent draws would repeat about 30 times in 2000 calls.
module t;
  class C;
    randc bit [15:0] x;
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
      if (seen[c.x]) ok = 0;
      seen[c.x] = 1;
    end
    verdict("no repeat", ok);
  end
endmodule
