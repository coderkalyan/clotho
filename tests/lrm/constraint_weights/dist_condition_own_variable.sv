// The condition of a dist can use the variable that the dist applies to. All 4 values are possible, so
// the condition is true in 1/2 of the calls, and the weights hold there (18.5.3, 18.5.6, 18.5.9).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { if (x > 1) x dist {2 := 1, 3 := 3}; }
  endclass

  C c;
  int count[4];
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
    if (!near(count[0], 1000) || !near(count[1], 1000)) ok = 0;
    if (!near(count[2], 500) || !near(count[3], 1500)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
