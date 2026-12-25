// 6.19.3: ports of an enumerated type connect to variables of that type.
typedef enum logic [1:0] {red, green, blue} color_t;

module sub(input color_t i, output color_t o);
  assign o = i;
endmodule

module top;
  color_t a = blue;
  color_t b;
  sub u(.i(a), .o(b));
  initial #1 $display("%0d", b);
endmodule
