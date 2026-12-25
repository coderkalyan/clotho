// 7.2.2: a default member value is given by an assignment, so it is converted
// to the type of the member.
module t;
  struct {
    int       i = 2.6;
    int       w = 8'shF0;
    real      r = 3;
    bit [3:0] b = 4'b1x1z;
  } s;

  initial begin
    $display("%0d %0d", s.i, s.w);
    $display("%0.2f", s.r / 2);
    $display("%b", s.b);
  end
endmodule
