module top;
  int n;
  task automatic post(input int v);
    n <= v;
  endtask
  initial begin
    post(3);
    #1 $display("n=%0d", n);
  end
endmodule
