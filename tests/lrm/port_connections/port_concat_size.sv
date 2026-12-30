// 23.3.3, 7.6, 10.10: a port connection is a continuous assignment, so a concatenation with
// another number of elements than the port has leaves the whole port as it is.
typedef struct { int f [2]; int k; } pair_t;

module var_port(input int f [2]);
  time changed;
  always @(f[0]) changed = $time;
endmodule

module net_port(input wire integer f [2]);
endmodule

module struct_port(input pair_t x);
endmodule

module top;
  int d [] = '{1, 2};
  integer di [] = '{1, 2};
  int other [2] = '{3, 4};
  int k = 5;
  bit c = 1;

  var_port a(.f({d}));
  net_port n(.f({di}));
  struct_port s(.x('{{d}, k}));
  var_port m(.f(c ? {d} : other));

  initial begin
    #1 $display("%p %p %p %p", a.f, n.f, s.x, m.f);
    d = '{3};
    di = '{3};
    k = 6;
    #1 $display("%p %p %p %p %0d", a.f, n.f, s.x, m.f, a.changed);
    d = '{7, 8};
    di = '{7, 8};
    #1 $display("%p %p %p %p %0d", a.f, n.f, s.x, m.f, a.changed);
    c = 0;
    d = '{9};
    #1 $display("%p %p", a.f, m.f);
  end
endmodule
