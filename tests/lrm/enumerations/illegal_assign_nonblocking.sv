// 6.19.3: a nonblocking assignment of an integer needs a cast.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c;
  initial begin
    c <= 1;
    $display("done");
  end
endmodule
