// 7.7, 7.6: a fixed-size array of structs is copied into a queue formal, whose elements can
// be written and added without changing the actual.
module top;
  typedef struct {
    int a;
    int b;
  } pair_t;
  pair_t ps [2];
  function automatic void take(pair_t o [$]);
    o[0].b = 0;
    o.push_back(o[1]);
    $display("inside %0d: %0d %0d, %0d %0d, %0d %0d", o.size(),
             o[0].a, o[0].b, o[1].a, o[1].b, o[2].a, o[2].b);
  endfunction
  initial begin
    ps[0] = '{1, 2};
    ps[1] = '{3, 4};
    take(ps);
    $display("actual: %0d %0d, %0d %0d", ps[0].a, ps[0].b, ps[1].a, ps[1].b);
    $finish;
  end
endmodule
