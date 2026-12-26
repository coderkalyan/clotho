// With a random condition the two branches have their own weights for the same variable (18.5.3,
// 18.5.6; request: ruling on random conditions).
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
      count[c.g][c.x]++;
    end
    if (!near(count[0][0], 1500) || !near(count[0][1], 500)) ok = 0;
    if (!near(count[1][0], 500) || !near(count[1][1], 1500)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
