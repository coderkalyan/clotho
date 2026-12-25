// 7.2.2, 7.5.1: elements that new[] creates get the default member values, also
// those that pad a longer copy.
module t;
  typedef struct {
    int a = 5;
    int b;
  } st;
  st d[];

  initial begin
    d = new[1];
    $display("%0d %0d", d[0].a, d[0].b);
    d[0].a = 50;
    d = new[2](d);
    $display("%0d %0d %0d %0d", d[0].a, d[0].b, d[1].a, d[1].b);
  end
endmodule
