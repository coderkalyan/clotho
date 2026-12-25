// 10.8, 6.19.3, 11.4.11, by a ruling: ?: with arms of one enum type can be assigned to
// that type without a cast, also the merged value of an ambiguous condition.
module t;
  typedef enum logic [1:0] {RED = 2'b01, GREEN = 2'b10, BLUE = 2'b11} col_t;
  typedef enum logic [1:0] {NEAR = 2'b01, FAR = 2'b10} pos_t;
  col_t e;
  logic zero = 1'b0, one = 1'b1, cx = 1'bx;
  initial begin
    e = zero ? RED : GREEN;
    $display("0 ? RED : GREEN: %s", e.name());
    e = zero ? RED : one ? BLUE : GREEN;
    $display("0 ? RED : 1 ? BLUE : GREEN: %s", e.name());
    e = cx ? RED : BLUE;
    $display("x ? RED : BLUE: %b", e);
  end
endmodule
