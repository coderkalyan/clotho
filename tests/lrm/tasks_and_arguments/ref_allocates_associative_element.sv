module top;
  int h[int];
  task automatic look(ref int r);
    $display("in task: %0d entries, value %0d", h.num(), r);
  endtask
  initial begin
    look(h[5]);
    $display("after: exists %0d", h.exists(5));
  end
endmodule
