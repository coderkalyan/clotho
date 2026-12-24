// A vector is not assignment compatible with an enumeration, so it cannot be
// connected to an enumeration port without a cast.
typedef enum logic [1:0] {RED, GREEN, BLUE} color_t;

module child(input var color_t e);
endmodule

module top;
  logic [1:0] bits;
  child c(bits);
endmodule
