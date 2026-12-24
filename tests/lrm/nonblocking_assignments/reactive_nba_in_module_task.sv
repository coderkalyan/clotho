// 4.4.2.8, 24.5: the region set being executed, not the place of the code, selects
// Re-NBA, so a module task called from a program keeps its order with the program.
module top;
  int b = 0;

  task put(input int v);
    b <= v;
  endtask

  program p;
    initial begin
      #1 put(1);
      b <= 2;
      #1 $display("b=%0d", b);
    end
  endprogram
endmodule
