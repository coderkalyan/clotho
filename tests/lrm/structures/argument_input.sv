// 7.2.2, 13.5.1: a structure is passed to a subroutine as a whole and by value;
// changes to the argument do not reach the actual.
module t;
  typedef struct {
    int a;
    int q[2];
  } st;
  st s;

  function automatic int f(st x);
    x.a += 100;
    x.q[1] += 100;
    return x.a + x.q[1];
  endfunction

  initial begin
    s.a = 1;
    s.q[1] = 2;
    $display("%0d", f(s));
    $display("%0d %0d", s.a, s.q[1]);
  end
endmodule
