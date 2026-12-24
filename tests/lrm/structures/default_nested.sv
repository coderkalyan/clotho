// 7.2.2: the default member values of a structure type also apply where the
// type is that of a member, or of the elements of a member.
module t;
  typedef struct {
    int a = 1;
    int b = 2;
  } in_t;
  struct {
    in_t x;
    in_t y[2];
    int  c = 3;
  } s;

  initial begin
    $display("%0d %0d", s.x.a, s.x.b);
    $display("%0d %0d %0d %0d", s.y[0].a, s.y[0].b, s.y[1].a, s.y[1].b);
    $display("%0d", s.c);
  end
endmodule
