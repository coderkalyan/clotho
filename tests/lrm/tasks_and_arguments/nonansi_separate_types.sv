module top;
  int s;
  int d;
  task addsub;
    output sum, diff;
    input a, b;
    int sum, diff;
    int a, b;
    sum = a + b;
    diff = a - b;
  endtask
  initial begin
    addsub(s, d, 100, 58);
    $display("sum=%0d diff=%0d", s, d);
  end
endmodule
