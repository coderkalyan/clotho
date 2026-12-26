// A dist in a foreach gives each element its own weights, which can use the loop variable
// (18.5.3, 18.5.7.1).
module t;
  class C;
    rand bit a[3];
    constraint c { foreach (a[i]) a[i] dist {0 := 1, 1 := 1 + 2 * i}; }
  endclass

  C c;
  int count[3];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // The elements are 1 in 1/2, 3/4 and 5/6 of the calls.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      foreach (count[i]) if (c.a[i]) count[i]++;
    end
    if (!near(count[0], 2000) || !near(count[1], 3000) || !near(count[2], 3333)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
