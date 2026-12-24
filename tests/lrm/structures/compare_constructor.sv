// 11.2.2: structure and array constructors are aggregate expressions and can be
// operands of a comparison.
module t;
  typedef struct {
    int a;
    int b;
  } st;
  typedef int arr_t[3];
  st s;
  arr_t v;

  initial begin
    s.a = 1;
    s.b = 2;
    v[0] = 4;
    v[1] = 5;
    v[2] = 6;
    $display("structure %b %b", s == st'{1, 2}, s == st'{1, 3});
    $display("structure case %b %b", s === st'{1, 2}, s === st'{1, 3});
    $display("array %b %b", v == arr_t'{4, 5, 6}, v != arr_t'{4, 5, 7});
  end
endmodule
