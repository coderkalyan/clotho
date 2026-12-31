// The bounds of a range are compared as signed if the expression and the bounds are signed:
// [-2:1] has the 4 values -2, -1, 0 and 1 (18.5.3, 11.4.13).
module t;
  class C;
    rand bit signed [2:0] x;
    constraint c { x dist {[-2:1] := 1, 3 := 4}; }
  endclass

  C c;
  int count[-4:3];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x]++;
    end
    foreach (count[i])
      if (i >= -2 && i <= 1) begin
        if (!near(count[i], 500)) ok = 0;
      end
      else if (i == 3) begin
        if (!near(count[i], 2000)) ok = 0;
      end
      else if (count[i] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
