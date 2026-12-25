// 10.9.1, 6.19.3: an item is assigned to its element, and an integer needs a cast to be assigned to
// an enumeration.
module top;
  typedef enum { RED, GREEN } color_t;
  color_t c [2];
  initial begin
    c = '{RED, 1};
    $display("%0d %0d", c[0], c[1]);
  end
endmodule
