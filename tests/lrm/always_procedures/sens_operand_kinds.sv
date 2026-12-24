// 9.2.2.2.1: every net or variable that is read is in the list, whatever its kind.
module child(input logic [7:0] a, output logic [7:0] y);
  always_comb y = a;
endmodule

module top;
  class C;
    static int v;
  endclass

  union packed {
    logic [7:0] x;
    logic [7:0] z;
  } u;

  logic [7:0] n = 1;
  real r = 1.0;
  string s = "a";
  logic [199:0] v = '0;
  int da [] = '{1, 2};
  int q [$] = {1, 2};
  int i = 1;

  logic [7:0] y_net, y_union;
  real y_real;
  string y_string;
  logic y_wide;
  int y_dynamic, y_front, y_size, y_static;

  child c(.a(n), .y(y_net));
  always_comb y_real = r;
  always_comb y_string = s;
  always_comb y_wide = v[150];
  always_comb y_union = u.x;
  always_comb y_dynamic = da[i];
  always_comb y_front = q[0];
  always_comb y_size = q.size();
  always_comb y_static = C::v;

  initial begin
    #1;
    n = 9;
    r = 1.5;
    s = "b";
    v[150] = 1'b1;
    u.z = 5;
    da[1] = 9;
    void'(q.pop_front());
    C::v = 5;
    #1;
    $display("net, through an input port: %0d", y_net);
    $display("real: %0.1f", y_real);
    $display("string: %s", y_string);
    $display("bit of a wide vector: %b", y_wide);
    $display("union, written as another member: %0d", y_union);
    $display("dynamic array element: %0d", y_dynamic);
    $display("queue element, after pop_front: %0d", y_front);
    $display("queue size: %0d", y_size);
    $display("static class property: %0d", y_static);
  end
endmodule
