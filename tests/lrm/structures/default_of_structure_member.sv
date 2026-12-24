// 7.2.2: a member that is itself a structure can be given a default member
// value, which is then the value of that member and of no other.
module t;
  typedef struct {
    int a = 1;
    int b = 2;
  } in_t;
  struct {
    in_t x = '{8, 9};
    in_t y;
  } s;

  initial begin
    $display("%0d %0d", s.x.a, s.x.b);
    $display("%0d %0d", s.y.a, s.y.b);
  end
endmodule
