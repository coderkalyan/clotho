// 6.19.3, 6.20.2: an integer is not assignment compatible with an enumerated parameter.
module top;
  typedef enum {red, green, blue} color_t;
  localparam color_t P = 1;
  initial $display("done");
endmodule
