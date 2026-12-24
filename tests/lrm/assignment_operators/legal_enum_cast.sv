// 6.19.4: with a cast, an integral result can be assigned to an enum.
module top;
  typedef enum {RED, GREEN, BLUE} color_t;
  color_t c;
  int i;
  initial begin
    c = RED;
    c = color_t'(c + 1);
    c = color_t'(c + 1);
    $display("c=%s", c.name());
    c = color_t'((i = GREEN));
    $display("c=%s i=%0d", c.name(), i);
  end
endmodule
