module top;
  int h = 6;
  int n;
  task automatic drive;
    assign n = h;
  endtask
  initial begin
    drive();
    #1 $display("n=%0d", n);
  end
endmodule
