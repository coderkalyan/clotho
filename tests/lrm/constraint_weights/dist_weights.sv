// Single values are chosen in proportion to their weights. := and :/ mean the same for a single
// value, and an item without a weight has weight 1 (18.5.3).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { x dist {1 := 2, 2 :/ 5, 3}; }
  endclass

  C c;
  int count[4];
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
      count[c.x]++;
    end
    if (count[0] != 0) ok = 0;
    if (!near(count[1], 1000) || !near(count[2], 2500) || !near(count[3], 500)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
