// A value of a random variable for which a weight is x is no solution. The call succeeds with
// another value: 6 / d is x only if d is 0 (18.5.3, 18.3, 11.4.3).
module t;
  class C;
    rand bit [1:0] d;
    rand bit x;
    constraint c { x dist {0 := 6 / d, 1 := 1}; }
  endclass

  C c;
  int total[4], zero[4];
  bit failed, ok;

  // By the Hoeffding bound a count of at most 14000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 375 && n < expected + 375;
  endfunction

  // The weights of 0 and 1 are 6 to 1, 3 to 1 and 2 to 1 for d = 1, 2 and 3.
  initial begin
    c = new;
    repeat (14000) begin
      if (c.randomize() != 1) failed = 1;
      total[c.d]++;
      if (c.x == 0) zero[c.d]++;
    end
    if (failed) $display("a call failed");
    if (total[0] == 0) $display("d is never 0");
    else $display("d is 0");
    ok = 1;
    for (int i = 1; i < 4; i++)
      if (total[i] == 0 || !near(zero[i], total[i] * (6 / i) / (6 / i + 1))) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
