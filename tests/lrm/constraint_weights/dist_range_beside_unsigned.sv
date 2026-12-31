// The bounds of a range are compared with the expression by themselves. The unsigned item 32'd7 does
// not make them unsigned, so [-2:1] has the 4 values -2 to 1 (18.5.3, 11.4.13, 11.8.1).
module t;
  class C;
    rand int i;
    constraint c { i dist {[-2:1] := 1, 32'd7 := 4}; }
  endclass

  C c;
  int count[-2:1];
  int seven;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // With unsigned bounds the range would be empty, and i would always be 7.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.i >= -2 && c.i <= 1) count[c.i]++;
      else if (c.i == 7) seven++;
      else ok = 0;
    end
    foreach (count[k]) if (!near(count[k], 500)) ok = 0;
    if (!near(seven, 2000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
