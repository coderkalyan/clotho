// 6.19.3, 6.19.4: enumerations are cast to integers in expressions, also two different ones
// together, and an integer or another enumeration is cast back explicitly.
module top;
  typedef enum {red, green, blue, yellow, white, black} color_t;
  typedef enum {Mo, Tu, We, Th, Fr, Sa, Su} week_t;
  color_t c;
  week_t w;
  integer a, b;
  int i;
  initial begin
    a = blue * 3;
    c = yellow;
    b = c + green;
    $display("member %0d, variable %0d", a, b);
    $display("compared %0d", 3 == c);
    w = Su;
    i = c + w;
    $display("two enumerations %0d", i);
    c = color_t'(c + 1);
    $display("cast sum %0d", c);
    c = color_t'(Tu);
    $display("cast member %0d", c);
  end
endmodule
