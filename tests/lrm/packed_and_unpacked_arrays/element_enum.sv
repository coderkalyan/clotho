module top;
  typedef enum {RED, GREEN, BLUE} color_t;
  color_t c [2];
  color_t v;
  initial begin
    c[1] = BLUE;
    v = c[0];
    $display("%s", v.name());
    v = c[1];
    $display("%s", v.name());
  end
endmodule
