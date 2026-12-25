// 7.8.5: a queue of 4-state elements without x or z is a valid index, and all of its
// elements count.
module top;
  typedef logic [3:0] q_t[$];
  int c[q_t];
  q_t k;
  initial begin
    k = {4'b0101, 4'b1010};
    c[k] = 1;
    k = {4'b0101, 4'b1111};
    c[k] = 2;
    k = {4'b0101, 4'b1010};
    $display("num %0d value %0d", c.num(), c[k]);
  end
endmodule
