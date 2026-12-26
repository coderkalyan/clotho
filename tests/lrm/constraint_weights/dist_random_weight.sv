// A weight can depend on a random variable. If that variable is solved first, its new value
// gives the weights (18.5.3, 18.5.9; request: ruling on random weights).
module t;
  class C;
    rand bit m, x;
    constraint c { x dist {0 := (m ? 1 : 9), 1 := (m ? 9 : 1)}; }
    constraint order { solve m before x; }
  endclass

  C c;
  int count[2][2];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // With the value of m from before the call all four counts would be 1000.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.m][c.x]++;
    end
    if (!near(count[0][0], 1800) || !near(count[0][1], 200)) ok = 0;
    if (!near(count[1][0], 200) || !near(count[1][1], 1800)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
