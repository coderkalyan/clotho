// 6.5, 10.4.2: a nonblocking assignment to a member updates that member only,
// so several to one structure all take effect, packed or unpacked.
module t;
  typedef struct {
    int a;
    int b;
  } st;
  st x, y;
  struct packed {
    logic [3:0] a;
    logic [3:0] b;
  } p;

  initial begin
    x.a = 1;
    x.b = 2;
    p = 8'h34;
    x.a <= x.b;
    x.b <= x.a;
    p.a <= p.b;
    p.b <= p.a;
    #1 $display("%0d %0d %h", x.a, x.b, p);
    y.a = 7;
    y.b = 8;
    x <= y;
    x.a <= 9;
    #1 $display("%0d %0d", x.a, x.b);
  end
endmodule
