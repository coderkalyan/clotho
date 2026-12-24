// 8.23, 8.25: a type declared in a parameterized class is sized by the specialization
// that prefixes it.
virtual class C #(type T = logic, int SIZE = 1);
  typedef logic [SIZE-1:0] vec_t;
  typedef T arr_t [SIZE];
  typedef struct {
    vec_t m0;
    arr_t m1;
  } st_t;
endclass

module t;
  C#(byte, 3)::vec_t v;
  C#(byte, 3)::arr_t a;
  C#(shortint, 4)::st_t s;
  initial begin
    $display("vector %0d", $bits(v));
    $display("array %0d of %0d", $size(a), $bits(a[0]));
    $display("struct %0d, %0d of %0d", $bits(s.m0), $size(s.m1), $bits(s.m1[0]));
  end
endmodule
