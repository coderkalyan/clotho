module m;
  int x = 5;
  task automatic t(const ref int r);
    fork
      #1 $display("%0d", r);
    join_none
  endtask
  initial t(x);
endmodule
