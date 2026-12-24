module top;
  int y = 1;
  task automatic post(ref static int r);
    r <= 3;
  endtask
  initial begin
    post(y);
    $display("at return y=%0d", y);
    #1 $display("later y=%0d", y);
  end
endmodule
