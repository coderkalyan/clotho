module test;
  int a = 2;
  int b = 3;

  initial begin
    if (a + b matches 5) $display("5 match");
    else $display("5 no match");
    if (a + b matches 4) $display("4 match");
    else $display("4 no match");
  end
endmodule
