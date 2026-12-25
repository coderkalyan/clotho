// 6.19.4: a sum with an enumeration is an integer and needs a cast to be assigned back.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c;
  initial begin
    c = c + 1;
    $display("done");
  end
endmodule
