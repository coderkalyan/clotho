// 4.9.3: the values from before the assignment determine its targets, so an index that the same
// pattern assigns is read before it changes. 10.9: the target is an array, a structure or packed.
module t;
  typedef struct { int n; int d; } pair;
  typedef struct packed { logic d; logic [1:0] n; } bits;
  int k, m [3];
  int words [2] = '{1, 77};
  pair p = '{2, 55};
  logic [1:0] i;
  logic [3:0] v;
  initial begin
    k = 0;
    m = '{0, 0, 0};
    '{k, m[k]} = words;
    $display("array %0d %0d %0d %0d", k, m[0], m[1], m[2]);
    k = 0;
    m = '{0, 0, 0};
    '{k, m[k]} = p;
    $display("structure %0d %0d %0d %0d", k, m[0], m[1], m[2]);
    i = 2;
    v = 0;
    bits'{v[i], i} = 3'b1_01;
    $display("packed %0d %b", i, v);
  end
endmodule
