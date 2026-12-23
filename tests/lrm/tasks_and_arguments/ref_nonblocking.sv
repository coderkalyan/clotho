module top;
  int y;
  task automatic post(ref int r);
    r <= 3;
  endtask
  initial begin
    post(y);
    #1 $display("y=%0d", y);
  end
endmodule
