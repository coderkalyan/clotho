// 24.3: without an initial procedure in any program there is no implicit $finish.
module top;
  initial #10 $display("module ran");
endmodule

program p;
  int x = 1;
endprogram
