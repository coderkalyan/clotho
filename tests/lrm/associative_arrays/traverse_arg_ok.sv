// 7.9.8: legal counterpart of traverse_arg_string.
module top;
  int a[int];
  int ix;
  string s;
  initial begin
    a[3] = 1;
    void'(a.first(ix));
    $display("num %0d", a.num());
  end
endmodule
