// 20.6.2, 20.7: a queue inside a struct or another queue reports its own state.
module top;
  struct {
    int i;
    int q[$];
  } s;
  int qq[$][$];
  initial begin
    s.q = '{1, 2};
    qq[0] = '{1, 2, 3};
    qq[1] = '{4};
    $display("struct member: size %0d right %0d bits %0d",
             $size(s.q), $right(s.q), $bits(s.q));
    $display("queue element: size %0d right %0d bits %0d",
             $size(qq[1]), $right(qq[1]), $bits(qq[1]));
  end
endmodule
