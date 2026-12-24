// A nonblocking assignment to a string samples the right-hand side now and
// updates the variable later.
module t;
  string a, b;
  initial begin
    a = "0123456789012345678901234567890123456789";
    b = "old";
    b <= a;
    a[0] = "X";
    $display("before [%s]", b);
    #1 $display("after [%s]", b);
  end
endmodule
