// 6.7.1 a): any 4-state integral type is valid for a net: integer, and an enumeration
// whose base type is 4-state.
module top;
  typedef enum logic [1:0] {IDLE = 2'b00, BUSY = 2'b10} state_t;
  wire integer i = -5;
  wire state_t s = BUSY;
  wire state_t z;
  initial #1 $display("%0d %b %b", i, s, z);
endmodule
