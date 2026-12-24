// 9.4.2: an event expression is singular; an unpacked structure is not.
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;

  pair_t s = '{1, 2};

  always @(s) $display("change at %0d", $time);

  initial #1 s.a = 5;
endmodule
