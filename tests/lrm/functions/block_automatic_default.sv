// 6.21, 6.8: automatic variables without an initializer return to the default
// value of their type on each entry to the block.
module top;
  typedef struct { int i; real r; } pair_t;

  initial
    for (int i = 0; i < 2; i++) begin
      automatic logic [3:0] l;
      automatic pair_t p;
      automatic string s;
      automatic int q[$];
      $display("%b %0d %.1f [%s] %0d", l, p.i, p.r, s, q.size());
      l = 4'd1;
      p.i = 2;
      p.r = 3.5;
      s = "old";
      q.push_back(4);
    end
endmodule
