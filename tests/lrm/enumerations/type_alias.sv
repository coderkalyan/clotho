// 6.19.4, 6.22.1: a typedef that renames an enumeration is the same type, so no cast is needed.
module top;
  typedef enum {red, green, blue} color_t;
  typedef color_t paint_t;
  color_t c;
  paint_t p;
  initial begin
    p = green;
    c = p;
    p = c.next();
    $display("%s %s", c.name(), p.name());
  end
endmodule
