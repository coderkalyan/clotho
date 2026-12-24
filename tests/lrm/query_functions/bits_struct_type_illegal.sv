// 20.6.2: a struct type that contains a queue is dynamically sized.
module top;
  typedef struct {int i; int q[$];} s_t;
  initial $display("%0d", $bits(s_t));
endmodule
