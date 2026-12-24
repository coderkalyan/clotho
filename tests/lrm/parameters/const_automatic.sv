// 6.20.6: an automatic const is set in each call, from any expression.
module top;
  int v = 10;
  task automatic t(int n);
    const int c = n * v;
    if (n > 1) t(n - 1);
    $display("%0d %0d", n, c);
  endtask
  initial begin
    t(2);
    v = 100;
    t(1);
  end
endmodule
