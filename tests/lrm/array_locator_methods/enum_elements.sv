// Enumerated elements are ordered by value and returned with their type (7.12.1, 6.19.4).
module top;
  typedef enum {RED, GREEN, BLUE} color_e;
  color_e a[5:3] = '{RED, BLUE, GREEN};
  color_e r[$];
  initial begin
    r = a.find_first(x) with (x > RED);
    $display("first %s", r[0].name());
    r = a.max();
    $display("max %s", r[0].name());
    r = a.min();
    $display("min %s", r[0].name());
  end
endmodule
