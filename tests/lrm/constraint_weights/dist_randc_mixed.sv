// The expression can contain a randc variable next to a rand variable. The randc variable is solved
// first and keeps its cycle, and the weights then act on the rand variable (18.5.3, 18.4.2).
module t;
  class C;
    randc bit [1:0] x;
    rand bit [1:0] y;
    constraint c { x + y dist {3 := 9, [0:2] :/ 1}; }
  endclass

  C c;
  int total[4], three[4];
  bit cycle_ok, weights_ok;

  // By the Hoeffding bound a count of 1000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 100 && n < expected + 100;
  endfunction

  // 4000 calls are 1000 cycles of x. For x=3 the only possible sum is 3.
  initial begin
    c = new;
    cycle_ok = 1;
    weights_ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) cycle_ok = 0;
      total[c.x]++;
      if (int'(c.x) + int'(c.y) == 3) three[c.x]++;
      if (int'(c.x) + int'(c.y) > 3) weights_ok = 0;
    end
    foreach (total[i]) if (total[i] != 1000) cycle_ok = 0;
    for (int i = 0; i < 3; i++) if (!near(three[i], 900)) weights_ok = 0;
    if (three[3] != total[3]) weights_ok = 0;
    if (cycle_ok) $display("cycle: ok");
    else $display("cycle: wrong");
    if (weights_ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
