// An operand that changes without changing the value of the argument causes no display.
module top;
  int a, b;

  initial begin
    $monitor("%0d: %0d", $time, a & b);
    a = 5;
    b = 4;
    #10 a = 6;
    #10 a = 1;
    #10 $finish;
  end
endmodule
