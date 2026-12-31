// If no item is wider than the expression, the sum of two 2-bit variables has 2 bits. default then
// covers all sums but 0, and no pair of operands is excluded (18.5.3, 11.8.2).
module t;
  class C;
    rand bit [1:0] a, b;
    constraint c { a + b dist {2'd0 := 1, default :/ 1}; }
  endclass

  C c;
  bit [1:0] sum2;
  int zero;
  bit seen[4][4];
  bit weights_ok, pairs_ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // 4 pairs have the sum 0 and 12 another one, so each pair has probability 1/24 or more.
  initial begin
    c = new;
    weights_ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) weights_ok = 0;
      sum2 = c.a + c.b;
      if (sum2 == 0) zero++;
      seen[c.a][c.b] = 1;
    end
    if (!near(zero, 2000)) weights_ok = 0;
    pairs_ok = 1;
    foreach (seen[i, j]) if (!seen[i][j]) pairs_ok = 0;
    if (weights_ok) $display("weights: ok");
    else $display("weights: wrong");
    if (pairs_ok) $display("all pairs occur");
    else $display("a pair is missing");
  end
endmodule
