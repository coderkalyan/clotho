module top;
  int q [2][$];
  initial begin
    q[1].push_back(4);
    q[1].push_back(5);
    $display("%0d %0d", q[0].size(), q[1].size());
    $display("%0d %0d", q[1][0], q[1][1]);
  end
endmodule
