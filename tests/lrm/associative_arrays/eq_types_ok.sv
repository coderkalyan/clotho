// 11.2.2: legal counterpart of eq_index_type.
module top;
  int a[int], b[int], c[byte];
  initial begin
    a[1] = 1;
    b[1] = 1;
    $display("%0d", a == b);
  end
endmodule
