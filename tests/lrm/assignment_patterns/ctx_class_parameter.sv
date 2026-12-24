// 10.8: a parameter override on the left of a class scope resolution operator takes a pattern.
module top;
  typedef struct { int x; int y; } pair_t;
  class calc #(parameter pair_t P = '{1, 2});
    static function int get();
      return 10 * P.x + P.y;
    endfunction
  endclass
  initial $display("%0d %0d", calc#()::get(), calc#(.P('{5, 6}))::get());
endmodule
