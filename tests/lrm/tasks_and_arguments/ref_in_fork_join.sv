module top;
  int y;
  task automatic work(ref int r);
    fork
      #2 r = 5;
    join
  endtask
  initial begin
    work(y);
    $display("y=%0d", y);
  end
endmodule
