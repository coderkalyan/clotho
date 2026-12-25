// A language element may follow the end of a directive on the same line (22.2).
`define A
module t;
  initial begin
    `undef A $display("after undef");
    `undefineall $display("after undefineall");
    `celldefine $display("after celldefine");
    `endcelldefine $display("after endcelldefine");
  end
endmodule
