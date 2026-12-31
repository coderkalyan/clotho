// The bounds of a range are not widened by other items. ~m is compared with x in 8 bits and is 8'hf0,
// although the item 3 has 32 bits, so the range has 16 values (18.5.3, 11.4.13, 11.8.2).
module t;
  class C;
    rand bit [7:0] x;
    bit [7:0] m = 8'h0f;
    constraint c { x dist {[~m:8'hff] := 1, 3 := 16}; }
  endclass

  C c;
  int lower_half, upper_half, three;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // In 32 bits ~m would be 32'hfffffff0. The range would be empty, and x would always be 3.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.x >= 8'hf8) upper_half++;
      else if (c.x >= 8'hf0) lower_half++;
      else if (c.x == 3) three++;
      else ok = 0;
    end
    if (!near(lower_half, 1000) || !near(upper_half, 1000) || !near(three, 2000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
