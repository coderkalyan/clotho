// The weights belong to the values of an expression of several variables, not to the
// combinations that give them: the sum 0 has 1 combination, the sum 3 has 4 (18.5.3).
module t;
  class C;
    rand bit [2:0] a, b;
    constraint c { a < 4; b < 4; a + b dist {0 := 1, 3 := 1}; }
  endclass

  C c;
  int count[8][8];
  int zero;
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
      count[c.a][c.b]++;
    end
    foreach (count[i, j])
      if (i == 0 && j == 0) begin
        if (!near(count[i][j], 2000)) ok = 0;
      end
      else if (i + j == 3) begin
        if (!near(count[i][j], 500)) ok = 0;
      end
      else if (count[i][j] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
