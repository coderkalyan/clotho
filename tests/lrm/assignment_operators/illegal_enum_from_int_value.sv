// 11.3.6, 6.19.3: the value of (i = GREEN) is an int, which an enum does not accept without a cast.
module top;
  typedef enum {RED, GREEN, BLUE} color_t;
  color_t c;
  int i;
  initial begin
    c = RED;
    c = color_t'(c + 1);
    c = color_t'(c + 1);
    $display("c=%s", c.name());
    c = (i = GREEN);
    $display("c=%s i=%0d", c.name(), i);
  end
endmodule
