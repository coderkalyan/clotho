// A variable that is solved first is chosen with the weights of its dist (18.5.3, 18.5.9).
module t;
  class C;
    rand bit x;
    rand bit [1:0] y;
    constraint c { x dist {0 := 1, 1 := 3}; x == 1 -> y == 0; }
    constraint order { solve x before y; }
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
      count[c.x][c.y]++;
    end
    if (!near(count[1][0], 3000)) ok = 0;
    foreach (count[i, j]) if (i == 0 && !near(count[i][j], 250)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
