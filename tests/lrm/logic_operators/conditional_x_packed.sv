// 6.11.1, 11.4.11: packed structures and enums are integral types, so with an
// ambiguous condition they are combined bit by bit.
module t;
  typedef struct packed {
    logic [3:0] hi;
    logic [3:0] lo;
  } p_t;
  typedef enum logic [2:0] {ONE = 3'b001, FIVE = 3'b101} e_t;
  p_t p = 8'h35, q = 8'h36;
  logic cx = 1'bx;
  initial begin
    $display("packed struct: %b", cx ? p : q);
    $display("enum: %b", cx ? ONE : FIVE);
  end
endmodule
