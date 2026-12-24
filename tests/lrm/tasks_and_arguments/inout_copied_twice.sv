module top;
  int y = 1;
  task bump(inout int r);
    #5 r = r + 10;
  endtask
  initial begin
    bump(y);
    $display("y=%0d", y);
  end
  initial #2 y = 100;
endmodule
