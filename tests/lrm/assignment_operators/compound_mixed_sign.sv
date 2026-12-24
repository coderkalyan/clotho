// 11.4.1, 11.8.1: the operation is signed only if both the target and the right-hand side are.
module top;
  logic signed [7:0] s;
  logic [7:0] u;
  initial begin
    u = 2;
    s = -8;
    s /= u;
    $display("unsigned %0d", s);
    s = -8;
    s /= 2;
    $display("signed %0d", s);
  end
endmodule
