module m;
  int x = 5;
  task automatic t(ref int r);
    fork
      #1 r = 6;
      #2;
    join_any
  endtask
  initial t(x);
endmodule
