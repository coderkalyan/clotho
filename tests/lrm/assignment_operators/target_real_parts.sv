// 11.4.1, 11.4.2, Table 11-1: a real inside an array, a structure or an object keeps its fraction.
module top;
  class Box;
    real r;
  endclass
  typedef struct {
    int n;
    real r;
  } item_t;
  real a[2];
  item_t s;
  Box h;
  real y;
  initial begin
    a[1] = 1.5;
    y = a[1]++;
    $display("element y=%4.2f a=%4.2f", y, a[1]);
    a[1] += 0.25;
    $display("element a=%4.2f", a[1]);
    s.r = 1.5;
    y = s.r++;
    $display("member y=%4.2f s=%4.2f", y, s.r);
    s.r += 0.25;
    $display("member s=%4.2f", s.r);
    h = new;
    h.r = 1.5;
    y = h.r++;
    $display("property y=%4.2f h=%4.2f", y, h.r);
    h.r += 0.25;
    $display("property h=%4.2f", h.r);
  end
endmodule
