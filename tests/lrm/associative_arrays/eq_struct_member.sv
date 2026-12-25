// 11.2.2, 11.4.5: structs that hold an associative array are compared with the entries of
// that array: values, indices and the members beside it.
module top;
  typedef struct {
    int k;
    int m[int];
  } s_t;
  s_t a, b;
  initial begin
    a.k = 1;
    a.m[1] = 2;
    b.k = 1;
    b.m[1] = 2;
    $display("same == %b != %b === %b", a == b, a != b, a === b);
    b.m[1] = 3;
    $display("value == %b != %b === %b", a == b, a != b, a === b);
    b.m[1] = 2;
    b.m[5] = 0;
    $display("extra entry == %b != %b === %b", a == b, a != b, a === b);
    a.m[5] = 0;
    b.k = 2;
    $display("other member == %b != %b === %b", a == b, a != b, a === b);
  end
endmodule
