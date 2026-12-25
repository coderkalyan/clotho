// 7.10.1: a write beyond $+1 is ignored, with a warning. The queue does not grow.
module top;
  int q[$] = {1, 2};

  initial begin
    q[3] = 9;
    $display("%0d: %0d %0d", q.size(), q[0], q[1]);
  end
endmodule
