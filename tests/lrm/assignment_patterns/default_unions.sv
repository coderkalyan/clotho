// 10.9.2: default does not enter a union. A packed union takes the value as a vector; an unpacked
// union takes a value of its own type whole.
module top;
  typedef union { int i; bit [31:0] b; } u_t;
  struct { int n; union packed { logic [7:0] a; logic [1:0][3:0] b; } p; } s;
  struct { u_t v; struct { u_t w; } in; } t;
  u_t u;
  initial begin
    s = '{default:1};
    $display("packed: %0d %h", s.n, s.p);
    u.i = 5;
    t = '{default:u};
    $display("unpacked: %0d %0d", t.v.i, t.in.w.i);
  end
endmodule
