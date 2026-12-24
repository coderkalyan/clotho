module top;
  task automatic work(input int a);
    int n;
    n = a + 1;
  endtask
  initial begin
    work(4);
    $display("a=%0d n=%0d", work.a, work.n);
  end
endmodule
