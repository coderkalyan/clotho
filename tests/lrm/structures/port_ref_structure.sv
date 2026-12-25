// 23.3.3.2: a ref port that is a structure shares the variable it is connected
// to, so both sides can write its members.
typedef struct {
  int a;
  int b;
} st;

module sub (ref st r);
  initial #1 r.a = r.b + 5;
endmodule

module t;
  st x;
  sub u (.r(x));

  initial begin
    x.a = 1;
    x.b = 2;
    #2 $display("%0d %0d", x.a, x.b);
    x.a = 9;
    $display("%0d %0d", u.r.a, u.r.b);
  end
endmodule
