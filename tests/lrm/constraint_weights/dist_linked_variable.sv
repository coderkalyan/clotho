// The weights of x hold although x=1 leaves 4 values for y and x=0 only one. The values of y are
// equally probable for a given x (18.5.3, 18.5.9; request: weights that can be met have to be).
module t;
  class C;
    rand bit x;
    rand bit [1:0] y;
    constraint c { x dist {0 := 1, 1 := 3}; x == 0 -> y == 0; }
  endclass

  C c;
  int count[2][4];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If the weights were multiplied by the number of solutions, x would be 0 in 1/13.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x][c.y]++;
    end
    if (!near(count[0][0], 1000)) ok = 0;
    foreach (count[i, j]) if (i == 1 && !near(count[i][j], 750)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
