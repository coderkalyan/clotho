// 6.19.3, 6.19.4: two different enumerations may be compared; their integer values are.
module top;
  typedef enum {red, green, blue} color_t;
  typedef enum {Mo, Tu, We} day_t;
  color_t c;
  day_t d;
  initial begin
    c = green;
    d = Tu;
    $display("equal %0d %0d", c == d, c == Mo);
    $display("less %0d %0d", c < We, c < d);
  end
endmodule
