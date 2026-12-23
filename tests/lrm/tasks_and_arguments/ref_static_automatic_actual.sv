module top;
  task automatic post(ref static int r, input int v);
    r <= v;
  endtask
  initial begin
    automatic int n;
    post(n, 1);
    #1 $display("n=%0d", n);
  end
endmodule
