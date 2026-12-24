module top;
  int f [2][3:1];
  int q [$][0:2];
  initial begin
    f = '{'{1, 2, 3}, '{4, 5, 6}};
    q = f;
    $display("size %0d", q.size());
    $display("q[0]: %0d %0d %0d", q[0][0], q[0][1], q[0][2]);
    $display("q[1]: %0d %0d %0d", q[1][0], q[1][1], q[1][2]);
    $finish;
  end
endmodule
