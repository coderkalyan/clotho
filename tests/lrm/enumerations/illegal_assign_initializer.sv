// 6.19.3: a variable's initializer that is an integer needs a cast.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c = 1;
  initial $display("done");
endmodule
