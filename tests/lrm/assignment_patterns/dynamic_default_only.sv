// 10.9.1, 7.6: a default names no element, so without index keys a dynamic array or queue becomes
// empty, also as a member that the default reaches. A tool may warn about it.
module top;
  int d [];
  struct { int n; int q [$]; } s;
  initial begin
    d = '{1, 2};
    d = '{default:0};
    $display("array: size=%0d", d.size());
    s = '{1, '{2, 3}};
    s = '{default:7};
    $display("member: n=%0d size=%0d", s.n, s.q.size());
  end
endmodule
