module test;
  int a = 1;
  int b = 2;

  initial begin
    if (a matches .n &&& b matches .n) $display("n %0d", n);
    else $display("no match");
  end
endmodule
