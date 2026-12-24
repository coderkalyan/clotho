// 6.19.3: a member may be the source of a continuous assignment without a cast.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c;
  assign c = blue;
  initial #1 $display("%0d", c);
endmodule
