module top;
  int y;
  task automatic later(ref static int r);
    fork
      #2 r = 5;
    join_none
  endtask
  initial begin
    later(y);
    #3 $display("y=%0d", y);
  end
endmodule
