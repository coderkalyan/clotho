// 7.9.11: a literal without a default replaces the whole contents, the earlier default
// included, so a nonexistent element reads as Table 7-1 again, with a warning.
module top;
  int a[int] = '{default: 9};
  initial begin
    a = '{1: 5};
    $display("%0d %0d", a[1], a[2]);
  end
endmodule
