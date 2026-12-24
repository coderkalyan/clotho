// The radix forms share the one active display list with $monitor.
module top;
  int a;
  logic [7:0] b;

  initial begin
    $monitor("decimal %0d: a=%0d", $time, a);
    a = 1;
    #10 $monitorh("hex %0d: b=", $time, b);
    b = 8'h1f;
    #10 a = 2;
    #10 b = 8'h2f;
    #10 $finish;
  end
endmodule
