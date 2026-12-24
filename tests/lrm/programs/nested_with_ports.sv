// 24.3: only nested programs without ports are implicitly instantiated.
module top;
  program p(input logic a);
    initial $display("p ran");
  endprogram
  initial #1 $display("top ran");
endmodule
