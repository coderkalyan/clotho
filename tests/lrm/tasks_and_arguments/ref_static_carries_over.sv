module top;
  int x;
  int y;
  task automatic post(ref static int a, int b);
    b <= 3;
  endtask
  initial begin
    post(x, y);
    #1 $display("y=%0d", y);
  end
endmodule
