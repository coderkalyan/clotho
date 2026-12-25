// 7.9.11, 10.9: a literal prefixed with its type is a value on its own, here an
// operand of ==.
module top;
  typedef int aa_t[int];
  aa_t a;
  initial begin
    a[3] = 4;
    a[1] = 2;
    $display("%0d", a == aa_t'{1: 2, 3: 4});
    $display("%0d", a == aa_t'{1: 2, 3: 5});
  end
endmodule
