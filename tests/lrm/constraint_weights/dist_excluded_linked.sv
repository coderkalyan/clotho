// If a value is impossible only because of another random variable, the other values keep the
// ratio of their weights: x cannot be 2 because y is above 1 then (18.5.3, 18.5.9).
module t;
  class C;
    rand bit [1:0] x, y;
    constraint c { x dist {0 := 1, 1 := 3, 2 := 4}; x <= y; y < 2; }
  endclass

  C c;
  int count[4][4];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If the weights were given up whenever 2 is picked first, x would be 1 in 1/2 or less of
  // those calls and not in 3/4.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x][c.y]++;
    end
    if (!near(count[0][0], 500) || !near(count[0][1], 500)) ok = 0;
    if (!near(count[1][1], 3000)) ok = 0;
    if (count[0][0] + count[0][1] + count[1][1] != 4000) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
