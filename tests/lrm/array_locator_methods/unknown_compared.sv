// unique tells x and z bits apart, as === does. min and max return one element and never
// one that is definitely beaten; which unknown or known one is left open (7.12.1, 11.4.5).
module top;
  logic [1:0] u[$] = '{2'b1x, 2'b10, 2'b1x, 2'b1z};
  logic [1:0] ur[$];
  integer lo[$] = '{5, 'x, 3};
  integer hi[$] = '{3, 'x, 5};
  integer un[$] = '{'x, 'x};
  integer r[$];
  int k[$];
  initial begin
    ur = u.unique();
    $display("unique: size %0d", ur.size());
    k = u.unique_index();
    $display("unique_index: size %0d", k.size());
    r = lo.min();
    $display("min: size %0d beaten %0d", r.size(), r[0] === 5);
    r = hi.max();
    $display("max: size %0d beaten %0d", r.size(), r[0] === 3);
    r = un.min();
    $display("all unknown: size %0d", r.size());
  end
endmodule
