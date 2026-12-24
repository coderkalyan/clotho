// 6.19.3, 10.8, by a ruling: each arm of ?: is checked as if assigned to the enum, so
// an arm of another enum type needs a cast.
module t;
  typedef enum logic [1:0] {RED = 2'b01, GREEN = 2'b10, BLUE = 2'b11} col_t;
  typedef enum logic [1:0] {NEAR = 2'b01, FAR = 2'b10} pos_t;
  col_t e;
  logic zero = 1'b0, one = 1'b1, cx = 1'bx;
  initial begin
    e = zero ? RED : FAR;
  end
endmodule
