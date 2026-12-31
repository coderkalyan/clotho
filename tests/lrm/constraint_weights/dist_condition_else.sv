// With a random condition the two branches have their own weights for the same variable. The weights
// hold among the solutions in which their branch applies (18.5.3, 18.5.6).
module t;
  class C;
    rand bit g, x;
    constraint c {
      if (g) x dist {0 := 1, 1 := 3};
      else x dist {0 := 3, 1 := 1};
    }
  endclass

  C c;
  int count[2][2];
  int total[2];
  bit ok;

  // By the Hoeffding bound a count of at most 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // How often g is 1 is not checked: the weights only give the shares of x for each g.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.g][c.x]++;
      total[c.g]++;
    end
    if (total[0] == 0 || total[1] == 0) ok = 0;
    if (!near(count[0][1], total[0] / 4) || !near(count[1][0], total[1] / 4)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
