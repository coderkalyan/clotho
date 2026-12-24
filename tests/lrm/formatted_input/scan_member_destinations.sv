// 21.3.4.3: the result is placed in the variable given by the argument, also when
// it is an array element, a structure member or a class property of type real.
module scan_member_destinations;
  class Box;
    real v;
  endclass
  typedef struct {
    int n;
    real v;
  } pair_t;
  real arr [0:2];
  pair_t p;
  Box b;
  int i;
  integer code;
  initial begin
    b = new;
    i = 1;
    arr = '{7.0, 8.0, 9.0};
    p.n = 5;
    code = $sscanf("1.5 2.5 3.5", "%f %f %f", arr[i], p.v, b.v);
    $display("%0d", code);
    $display("%f %f %f", arr[0], arr[1], arr[2]);
    $display("%0d %f", p.n, p.v);
    $display("%f", b.v);
  end
endmodule
