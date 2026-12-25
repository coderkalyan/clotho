module top;
  int b [1:3][0:2];
  task automatic fun(int a [3:1][3:1]);
    $display("a[3]: %0d %0d %0d", a[3][3], a[3][2], a[3][1]);
    $display("a[2]: %0d %0d %0d", a[2][3], a[2][2], a[2][1]);
    $display("a[1]: %0d %0d %0d", a[1][3], a[1][2], a[1][1]);
  endtask
  initial begin
    b = '{'{1, 2, 3}, '{4, 5, 6}, '{7, 8, 9}};
    fun(b);
    $finish;
  end
endmodule
