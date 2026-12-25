// A value that changes and returns within one step has changed, so the list is displayed.
module top;
  int a;

  initial begin
    $monitor("%0d: a=%0d", $time, a);
    #10 a = 1;
    a = 0;
    #10 a = 1;
    a <= 0;
    #10 $finish;
  end
endmodule
