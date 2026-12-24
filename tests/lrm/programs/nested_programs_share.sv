// 24.3: programs nested in a module share the variables of its scope.
module top;
  int shared = 0;
  program p1;
    initial #1 shared = 5;
  endprogram
  program p2;
    initial #2 $display("shared=%0d", shared);
  endprogram
endmodule
