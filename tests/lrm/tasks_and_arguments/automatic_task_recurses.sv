module top;
  int y;
  task automatic factorial(input int n, output int r);
    int below;
    if (n <= 1)
      r = 1;
    else begin
      #1 factorial(n - 1, below);
      r = n * below;
    end
  endtask
  initial begin
    factorial(5, y);
    $display("y=%0d at %0d", y, $time);
  end
endmodule
