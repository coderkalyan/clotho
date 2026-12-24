// 11.5.1: in a [0:7] vector the more significant bit has the lower address, so
// a part-select written high to low is reversed.
module t;
  localparam real R = 1.0;
  real        x = 2.0;
  logic       s = 1'b1;
  logic [7:0] d = 8'hA5;
  logic [0:7] u = 8'hA5;
  int         i = 2;
  logic [3:0] y;
  initial begin
    y = u[6:3];
    $display("%b", y);
  end
endmodule
