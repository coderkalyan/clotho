// 6.20.7: in a queue select $ may be used with operators.
module top;
  int q[$] = {10, 20, 30, 40};

  initial begin
    $display("$-1 %0d", q[$-1]);
    $display("$/2 %0d", q[$/2]);
    q[$-1] += 4;
    $display("written %0d: %0d %0d", q.size(), q[2], q[3]);
  end
endmodule
