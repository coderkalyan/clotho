// A macro name may be an escaped identifier. The one white space that ends it
// may precede the left parenthesis of the formal arguments (22.5.1).
`define \M@C (a=5, b=6) $display("%0d %0d", a, b)
module t;
  initial begin
    `\M@C (1);
    `\M@C ();
`ifdef \M@C
    $display("defined");
`endif
  end
endmodule
