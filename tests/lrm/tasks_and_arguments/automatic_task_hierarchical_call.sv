module child;
  task automatic show(input int a);
    $display("a=%0d", a);
  endtask
endmodule

module top;
  child u();
  initial u.show(3);
endmodule
