// 10.9.2, 6.11.1: packed structures and multidimensional packed arrays are not simple bit vectors,
// so default applies to each member or element of such a member.
module top;
  struct {
    struct packed { logic [3:0] h; logic [3:0] l; } p;
    logic [1:0][3:0] m;
    int n;
  } s;
  initial begin
    s = '{default:1};
    $display("p=%h", s.p);
    $display("m=%h", s.m);
    $display("n=%0d", s.n);
  end
endmodule
