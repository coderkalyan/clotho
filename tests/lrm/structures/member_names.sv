// 7.2: a member name does not clash with, or resolve to, a variable of the
// same name, a member of another structure, or the structure variable itself.
module t;
  int a;
  struct {
    int a;
    int n;
  } s;
  struct {
    string a;
    int    n;
  } n;

  initial begin
    a = 1;
    s.a = 2;
    s.n = 3;
    n.a = "four";
    n.n = 5;
    $display("%0d %0d %0d %s %0d", a, s.a, s.n, n.a, n.n);
  end
endmodule
