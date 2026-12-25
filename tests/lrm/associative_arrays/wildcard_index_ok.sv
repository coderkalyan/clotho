// 7.8.1: legal counterpart of wildcard_index_string and wildcard_index_real.
module top;
  int a[*];
  string s;
  real r;
  int i;
  initial begin
    s = "A";
    r = 1.0;
    i = 1;
    a[i] = 5;
    $display("num %0d", a.num());
  end
endmodule
