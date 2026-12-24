// 7.9.8: a traversal argument shall be assignment compatible with the index type.
module top;
  int a[int];
  int ix;
  string s;
  initial begin
    a[3] = 1;
    void'(a.first(s));
    $display("num %0d", a.num());
  end
endmodule
