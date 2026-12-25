// 11.3.6: an assignment in a loop condition is made each time the condition is evaluated.
module top;
  int i, n;
  initial begin
    i = 0;
    while ((n = i * i) < 20) i++;
    $display("i=%0d n=%0d", i, n);
  end
endmodule
