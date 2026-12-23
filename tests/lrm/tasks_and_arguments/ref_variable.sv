module top;
  int y;
  task automatic assign_five(ref int r);
    r = 5;
  endtask
  initial begin
    assign_five(y);
    $display("y=%0d", y);
  end
endmodule
