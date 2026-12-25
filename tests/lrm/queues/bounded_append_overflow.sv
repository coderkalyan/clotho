// 7.10.5: a write to element $+1 of a full bounded queue leaves no element beyond
// the bound, and gives a warning.
module top;
  int q[$:2] = {1, 2, 3};

  initial begin
    q[$+1] = 4;
    $display("%0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
  end
endmodule
