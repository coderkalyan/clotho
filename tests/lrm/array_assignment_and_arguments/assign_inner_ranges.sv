module top;
  int a [1:0][2:0];
  int b [0:1][0:2];
  initial begin
    b = '{'{1, 2, 3}, '{4, 5, 6}};
    a = b;
    $display("a[1][2]=%0d a[1][1]=%0d a[1][0]=%0d", a[1][2], a[1][1], a[1][0]);
    $display("a[0][2]=%0d a[0][1]=%0d a[0][0]=%0d", a[0][2], a[0][1], a[0][0]);
    $finish;
  end
endmodule
