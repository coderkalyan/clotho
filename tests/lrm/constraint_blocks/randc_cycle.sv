// A randc variable takes each value of its range once per cycle. Each cycle has a new random order
// (18.4.2).
module t;
  class C;
    randc bit [2:0] x;
  endclass

  C c;
  int failures;
  bit incomplete, reordered;
  bit [7:0] seen;
  bit [23:0] order, first_order;

  // All 100 cycles have the same order with probability below 1e-400.
  initial begin
    c = new;
    for (int i = 0; i < 100; i++) begin
      seen = 0;
      repeat (8) begin
        if (c.randomize() != 1) failures++;
        seen[c.x] = 1;
        order = {order[20:0], c.x};
      end
      if (seen != 8'hff) incomplete = 1;
      if (i == 0) first_order = order;
      else if (order != first_order) reordered = 1;
    end
    $display("failures: %0d", failures);
    $display("cycles: %s", incomplete ? "wrong" : "ok");
    $display("order changes: %b", reordered);
  end
endmodule
