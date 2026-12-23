module top;
  int y;
  task automatic post(ref static int r);
    r <= 3;
  endtask
  initial begin
    post(y);
    #1 $display("y=%0d", y);
  end
endmodule
