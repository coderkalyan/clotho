// An expression that takes another value and returns within one step has changed, so the list is
// displayed, once.
module top;
  int a, b;

  initial begin
    a = 1;
    b = 2;
    $monitor("%0d: %0d", $time, a + b);
    #10 a = a + 1;
    b = b - 1;
    #10 $finish;
  end
endmodule
