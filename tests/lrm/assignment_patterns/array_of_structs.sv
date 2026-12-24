// 5.10: for an array of structures the nested braces reflect the array, then the structure; each
// nested pattern can use either notation.
module top;
  typedef struct { int a; byte b; } ab_t;
  ab_t v [1:0];
  initial begin
    v = '{'{1, 2}, '{b:4, a:3}};
    $display("v[1]=%0d,%0d v[0]=%0d,%0d", v[1].a, v[1].b, v[0].a, v[0].b);
  end
endmodule
