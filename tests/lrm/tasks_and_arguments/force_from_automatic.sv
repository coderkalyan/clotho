module top;
  int h = 6;
  int n;
  task automatic drive(input int v);
    force n = v;
  endtask
  initial begin
    drive(3);
    #1 $display("n=%0d", n);
    h = 7;
    #1 $display("n=%0d", n);
  end
endmodule
