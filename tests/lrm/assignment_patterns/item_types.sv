// 10.9.1, 10.9.2: items are assigned to members of any type and converted as in that assignment;
// x and z bits stay in a 4-state member and become 0 in a 2-state one.
module top;
  typedef enum { RED, GREEN } color_t;
  struct { real r; int i; string s; color_t c; logic [3:0] l; bit [3:0] b; } v;
  string t [2];
  real z [2];
  initial begin
    v = '{1, 2.5, "ab", GREEN, 4'b1x0z, 4'b1x0z};
    $display("real: %0d", v.r == 1.0);
    $display("int: %0d", v.i);
    $display("string: %s", v.s);
    $display("enum: %0d", v.c);
    $display("logic: %b", v.l);
    $display("bit: %b", v.b);
    t = '{default:"x"};
    $display("string default: %s %s", t[0], t[1]);
    z = '{default:3};
    $display("real default: %0d %0d", z[0] == 3.0, z[1] == 3.0);
  end
endmodule
