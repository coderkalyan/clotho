module top;
  int a[];
  task automatic post(ref static int r, input int v);
    r <= v;
  endtask
  initial begin
    a = new[2];
    post(a[1], 2);
    #1 $display("a[1]=%0d", a[1]);
  end
endmodule
