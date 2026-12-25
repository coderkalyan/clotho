// 6.19.3: a continuous assignment of an integer needs a cast.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c;
  assign c = 2;
  initial #1 $display("done");
endmodule
