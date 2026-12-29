// An item can be a random variable. Where it equals another item, there is one value with both
// weights, and that is one legal combination and not two (18.5.3, 18.5.9).
module t;
  class C;
    rand bit [1:0] x, y;
    constraint c { x dist {y := 3, 0 := 1}; }
  endclass

  C c;
  int zero[4], same[4], total[4];
  bit ok;

  // By the Hoeffding bound a count of 14000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 375 && n < expected + 375;
  endfunction

  // y=0 has 1 legal x and each other y has 2, so y is 0 in 1/7.
  initial begin
    c = new;
    ok = 1;
    repeat (14000) begin
      if (c.randomize() != 1) ok = 0;
      total[c.y]++;
      if (c.x == 0) zero[c.y]++;
      if (c.x == c.y) same[c.y]++;
    end
    if (!near(total[0], 2000) || same[0] != total[0]) ok = 0;
    for (int i = 1; i < 4; i++) begin
      if (!near(same[i], 3000) || !near(zero[i], 1000)) ok = 0;
      if (same[i] + zero[i] != total[i]) ok = 0;
    end
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
