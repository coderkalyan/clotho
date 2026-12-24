module top;
  task note(int a = g);
    $display("called");
  endtask
  initial begin : caller
    int g;
    g = 2;
    $display("g=%0d", g);
  end
endmodule
