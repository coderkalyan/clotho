// A dist that a random condition implies has its weights where the condition is true. It does not
// change how often that is, which follows from the number of solutions (18.5.3, 18.5.5, 18.5.9).
module t;
  class C;
    rand bit g, x;
    constraint c { g -> x dist {0 := 1, 1 := 3}; }
  endclass

  C c;
  int count[2][2];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // The dist excludes no value of x, so g is 1 in 1/2 of the calls. If the weights were those of
  // the solutions, with 1 where g is 0, g would be 1 in 2/3.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.g][c.x]++;
    end
    if (!near(count[0][0], 1000) || !near(count[0][1], 1000)) ok = 0;
    if (!near(count[1][0], 500) || !near(count[1][1], 1500)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
