// 5.10: the C-like flat list is not allowed for an array of structures.
module top;
  typedef struct { int a; byte b; } ab_t;
  ab_t v [1:0];
  initial begin
    v = '{1, 2, 3, 4};
    $display("%0d %0d", v[1].a, v[0].a);
  end
endmodule
