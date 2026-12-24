// 11.3.2: shift, relational and equality operators associate left to right, also
// between different operators of one row of Table 11-2.
module t;
  logic [7:0] n0 = 0, n1 = 1, n2 = 2, n3 = 3, n5 = 5, n16 = 16, h81 = 8'h81;
  logic [7:0] r;
  initial begin
    r = n16 >> n2 >> n1;
    $display("16 >> 2 >> 1: %0d", r);
    r = h81 << n1 >> n1;
    $display("129 << 1 >> 1: %0d", r);
    r = n5 > n3 > n1;
    $display("5 > 3 > 1: %0d", r);
    r = n2 == n2 == n1;
    $display("2 == 2 == 1: %0d", r);
    r = n2 == n2 != n0;
    $display("2 == 2 != 0: %0d", r);
  end
endmodule
