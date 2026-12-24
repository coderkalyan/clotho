// 24.3 (Syntax 24-1), 6.21: the lifetime in a program header is the default for
// the variables of its tasks.
module top;
endmodule

program automatic p;
  task t(int n);
    int mine;
    mine = n;
    #(n) $display("mine=%0d", mine);
  endtask
  initial
    fork
      t(1);
      t(2);
    join
endprogram
