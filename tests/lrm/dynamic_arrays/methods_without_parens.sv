// 7.5.2, 7.5.3, 5.13: the empty parentheses of size() and delete() are optional.
module test;
  int d[];
  int n;
  initial begin
    d = new[3];
    n = d.size;
    $display("%0d", n);
    d.delete;
    $display("%0d", d.size);
  end
endmodule
