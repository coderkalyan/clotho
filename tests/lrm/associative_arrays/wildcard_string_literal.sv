// 7.8.1: a string literal indexes a wildcard array as a bit vector.
module top;
  int a[*];
  initial begin
    a["AB"] = 5;
    $display("exists %0d", a.exists(16'h4142));
    $display("num %0d", a.num());
  end
endmodule
