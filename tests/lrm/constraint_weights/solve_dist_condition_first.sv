// If the condition of a dist is solved first, it is uniform, and the weights act where it is true
// (18.5.3, 18.5.9).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { if (g) x dist {0 := 1, 1 := 3}; }
    constraint order { solve g before x; }
  endclass

  C c;
  int count[2][4];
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
    foreach (count[i, j]) if (i == 0 && !near(count[i][j], 500)) ok = 0;
    if (!near(count[1][0], 500) || !near(count[1][1], 1500)) ok = 0;
    if (count[1][2] != 0 || count[1][3] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
