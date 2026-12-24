module top;
  int b [3:1][4:1];
  task automatic fun(int a [3:1][3:1]);
    $display("%0d", a[3][3]);
  endtask
  initial begin
    fun(b);
  end
endmodule
