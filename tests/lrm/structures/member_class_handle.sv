// 7.2, 11.4.5: a class handle can be a member of an unpacked structure. It starts
// null; copying and comparing the structure copy and compare the handle, not
// the object.
module t;
  class box;
    int v;
  endclass
  typedef struct {
    box h;
    int k;
  } st;
  st x, y;

  initial begin
    $display("null %b", x.h == null);
    x.h = new;
    x.h.v = 3;
    x.k = 1;
    y = x;
    $display("same object %b %b", x == y, x === y);
    y.h.v = 4;
    y.k = 2;
    $display("copied %0d %0d", x.h.v, x.k);
    y = x;
    y.h = new;
    y.h.v = x.h.v;
    $display("other object %b %b", x == y, x === y);
  end
endmodule
