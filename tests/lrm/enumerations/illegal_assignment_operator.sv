// 6.19.4: += assigns an integer to the enumeration without a cast.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c;
  initial begin
    c += 2;
    $display("done");
  end
endmodule
