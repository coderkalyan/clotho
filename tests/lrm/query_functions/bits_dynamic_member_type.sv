// 20.6.2, Annex P: a struct type that contains a queue is dynamically sized too, so $bits does not take it.
module top;
  typedef struct {
    byte a;
    byte q [$];
  } s_t;
  int n;
  initial n = $bits(s_t);
endmodule
