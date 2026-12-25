// 6.19.3: a member may be assigned without a cast: initializer, blocking and nonblocking.
module top;
  typedef enum {red, green, blue} color_t;
  color_t a = green;
  color_t b, c;
  initial begin
    b = blue;
    c <= a;
    #1 $display("%0d %0d %0d", a, b, c);
  end
endmodule
