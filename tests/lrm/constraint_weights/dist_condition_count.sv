// How often a random condition is true follows from the number of legal combinations, also if the
// dist excludes values where it is true: 2 of 6 combinations have g=1 (18.5.3, 18.5.6, 18.5.9).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { if (g) x dist {0 := 1, 1 := 3}; }
  endclass

  C c;
  int count[2][4];
  bit ok;

  // By the Hoeffding bound a count of 6000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 250 && n < expected + 250;
  endfunction

  // If g were chosen before x, g=1 x=1 would be expected 2250 times.
  initial begin
    c = new;
    ok = 1;
    repeat (6000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.g][c.x]++;
    end
    for (int i = 0; i < 4; i++) if (!near(count[0][i], 1000)) ok = 0;
    if (!near(count[1][0], 500) || !near(count[1][1], 1500)) ok = 0;
    if (count[1][2] != 0 || count[1][3] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
