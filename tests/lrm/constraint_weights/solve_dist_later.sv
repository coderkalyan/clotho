// A variable that is solved later is chosen with the weights of its dist among the values that the
// earlier one leaves (18.5.3, 18.5.9).
module t;
  class C;
    rand bit s;
    rand bit [1:0] d;
    constraint c {
      if (s) d < 2; else d > 1;
      d dist {0 := 1, 1 := 3, 2 := 1, 3 := 3};
    }
    constraint order { solve s before d; }
  endclass

  C c;
  int count[4];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // s is 0 or 1 equally often both by the ordering and by the weights of d.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.d]++;
    end
    if (!near(count[0], 500) || !near(count[1], 1500)) ok = 0;
    if (!near(count[2], 500) || !near(count[3], 1500)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
