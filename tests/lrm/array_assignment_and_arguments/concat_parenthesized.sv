module top;
  int x;
  int y;
  int q [$];
  initial begin
    x = 1;
    y = 2;
    q = ({x, y});
    $display("%0d: %0d %0d", q.size(), q[0], q[1]);
    $finish;
  end
endmodule
