// A static cast to an enum converts to its base type and does not check the value.
module top;
  typedef enum {red, green, blue, yellow, white, black} colors_t;
  typedef enum logic [1:0] {C, D} four_t;
  colors_t c;
  four_t f;
  initial begin
    c = colors_t'(2 + 3);
    $display("member %0d", c);
    c = colors_t'(10);
    $display("outside %0d", c);
    c = colors_t'(1.6);
    $display("real %0d", c);
    f = four_t'(2'bx1);
    $display("state %b", f);
  end
endmodule
