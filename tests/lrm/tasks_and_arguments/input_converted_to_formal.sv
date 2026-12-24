module top;
  logic signed [7:0] s = -3;
  int n = 7;
  task show(input int a, input real b);
    $display("%0d %0.1f", a, b);
  endtask
  initial show(s, n);
endmodule
