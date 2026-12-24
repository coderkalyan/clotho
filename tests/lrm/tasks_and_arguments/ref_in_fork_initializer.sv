module top;
  int y = 1;
  task automatic capture(ref int r);
    fork
      automatic int k = r;
      #2 $display("k=%0d", k);
    join_none
  endtask
  initial begin
    capture(y);
    y = 9;
  end
endmodule
