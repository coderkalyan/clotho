// m = 0 allows four values of x and m = 1 only x = 2. The five solutions are
// equally probable, so m is 1 in a fifth of the calls, not in half of them.
module top;
  class C;
    rand bit m;
    rand bit [1:0] x;
    int q[$] = {0, 1, 3};
    constraint c { m -> foreach (q[i]) x != q[i]; }
  endclass

  // Each of the 5 solutions is expected 1000 times. By the Chernoff bound the
  // probability that any count is outside 800 to 1200 is below 5e-8.
  C c;
  int count[8];  // indexed by {m, x}
  int fails;
  bit ok;

  initial begin
    c = new;
    repeat (5000) begin
      if (c.randomize() != 1) fails++;
      count[{c.m, c.x}]++;
    end
    ok = 1;
    foreach (count[s])
      if (s < 4 || s == 6) begin
        if (count[s] < 800 || count[s] > 1200) ok = 0;
      end
      else if (count[s] != 0) ok = 0;
    $display("fails=%0d", fails);
    if (ok) $display("uniform: ok");
    else $display("uniform: wrong");
  end
endmodule
