module top;
  int y;
  task automatic post(ref static int r, input int v);
    r <= v;
  endtask
  task automatic relay(ref int r, input int v);
    post(r, v);
  endtask
  initial begin
    relay(y, 4);
    #1 $display("y=%0d", y);
  end
endmodule
