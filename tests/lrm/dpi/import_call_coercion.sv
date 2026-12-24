// 35.6.1: an input actual is converted to the formal's type as in an assignment.
module t;
  import "DPI-C" function int abs(input int a);
  import "DPI-C" function real sqrt(input real x);
  byte sb = -7;
  logic [7:0] ub = 8'hF9;
  longint wide = 64'h1_0000_0005;
  logic [3:0] unknown = 4'b1x01;
  int nine = 9;
  initial begin
    $display("sign extended %0d", abs(sb));
    $display("zero extended %0d", abs(ub));
    $display("truncated %0d", abs(wide));
    $display("x becomes 0: %0d", abs(unknown));
    $display("real rounded %0d", abs(-2.6));
    $display("int to real %0.1f", sqrt(nine));
  end
endmodule
