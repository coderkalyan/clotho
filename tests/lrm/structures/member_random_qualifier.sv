// 7.2 (footnote 20): a member of an unpacked structure can be declared with a
// random qualifier; apart from randomization it is an ordinary member.
module t;
  struct {
    rand  bit [7:0] a;
    randc bit [1:0] b;
    int             c;
  } s;

  initial begin
    s.a = 8'h5A;
    s.b = 2'b10;
    s.c = 3;
    $display("%h %b %0d", s.a, s.b, s.c);
  end
endmodule
