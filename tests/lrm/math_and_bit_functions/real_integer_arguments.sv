// 20.8.2, 10.8, 6.12.1: an integer passed to a real argument is evaluated as an
// integer expression, then converted by value with its own sign.
module top;
  int i, j;
  logic [7:0] u;
  initial begin
    i = 16;
    $display("sqrt %0.6f", $sqrt(i));
    u = 8'd200;
    $display("pow unsigned %0.6f", $pow(u, 2));
    i = -8;
    $display("pow signed %0.6f", $pow(i, 3));
    i = 7;
    j = 2;
    $display("sqrt of quotient %0.6f", $sqrt(i / j));
  end
endmodule
