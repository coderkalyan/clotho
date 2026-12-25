// 6.19.5.3, 6.19.5.4: the prototypes name the argument N, so it may be passed by name.
module top;
  typedef enum {A, B, C, D} e_t;
  e_t v;
  initial begin
    v = B;
    $display("%0d %0d", v.next(.N(2)), v.prev(.N(2)));
  end
endmodule
