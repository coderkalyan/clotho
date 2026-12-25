// 7.4.6, 11.4.5: two empty arrays are equal, whether never created or deleted.
module test;
  int a[];
  int b[];
  initial begin
    b = new[2];
    b.delete();
    $display("%b %b", a == b, a != b);
  end
endmodule
