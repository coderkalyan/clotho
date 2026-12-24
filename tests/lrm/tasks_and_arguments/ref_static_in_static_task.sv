module top;
  task note(ref static int r);
    $display("called");
  endtask
endmodule
