// $dumpvars takes modules and variables, not expressions.
module t;
  logic [3:0] a = 1, b = 2;
  initial begin
    $dumpfile("vcd_files_expression_argument.vcd");
    $dumpvars(0, a + b);
    #5 a = 3;
  end
endmodule
