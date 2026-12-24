module top;
  task automatic count;
    static int n = 10;
    n = n + 1;
    $display("n=%0d", n);
  endtask
  initial begin
    count();
    count();
  end
endmodule
