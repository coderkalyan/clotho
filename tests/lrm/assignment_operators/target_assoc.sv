// 7.8.7: a missing element that is read and written is first allocated with its initial value:
// the array's own default, the default of the element type, or the member initializers.
module top;
  typedef struct {
    int x = 1, y = 2;
  } xy_t;
  int a[int] = '{default:1};
  int n[string];
  integer i[string];
  xy_t b[int];
  initial begin
    a[1]++;
    $display("array default a=%0d num=%0d", a[1], a.num());
    n["k"] += 3;
    $display("int n=%0d num=%0d", n["k"], n.num());
    i["k"] += 3;
    $display("integer i=%0d num=%0d", i["k"], i.num());
    b[2].x++;
    $display("member x=%0d y=%0d num=%0d", b[2].x, b[2].y, b.num());
  end
endmodule
