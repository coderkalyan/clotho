// 11.3.6: the value of an assignment to an enum has the enum type and needs no cast.
module top;
  typedef enum {RED, GREEN, BLUE} color_t;
  color_t c1, c2;
  initial begin
    c2 = (c1 = GREEN);
    $display("c1=%s c2=%s", c1.name(), c2.name());
  end
endmodule
