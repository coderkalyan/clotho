module top;
  int h[int];
  task automatic hold(ref int r);
    h.delete(5);
    h[5] = 6;
    r = r + 10;
    $display("reference %0d", r);
  endtask
  initial begin
    h[5] = 2;
    hold(h[5]);
    $display("array %0d", h[5]);
  end
endmodule
