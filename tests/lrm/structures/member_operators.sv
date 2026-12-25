// 7.2: a member is a variable of its type, so assignment and increment
// operators apply to it, also in an array element.
module t;
  typedef struct {
    int  n;
    real r;
  } st;
  st s;
  st arr[2];

  initial begin
    s.n = 5;
    s.r = 1.5;
    s.n += 3;
    s.n++;
    s.r *= 2.0;
    arr[1].n -= 4;
    arr[1].n--;
    $display("%0d %0.1f %0d %0d", s.n, s.r, arr[0].n, arr[1].n);
  end
endmodule
