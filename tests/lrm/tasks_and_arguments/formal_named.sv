module top;
  task note(input int a);
    $display("called");
  endtask
  initial note(1);
endmodule
