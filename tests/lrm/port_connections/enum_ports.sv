// 23.3.3, 6.22.3: an enumeration value is assignment compatible with a vector,
// and a cast makes a vector acceptable to an enumeration port.
typedef enum logic [1:0] {RED, GREEN, BLUE} color_t;

module child(input var color_t e, output color_t o);
  assign o = BLUE;
endmodule

module top;
  logic [1:0] bits = 2'd1;
  logic [1:0] v;
  child c(color_t'(bits), v);

  initial begin
    #1 $display("port %0d", c.e);
    $display("vector %b", v);
  end
endmodule
