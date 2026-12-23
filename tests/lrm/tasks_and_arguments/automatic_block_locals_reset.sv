module top;
  task automatic count;
    repeat (2) begin
      int n;
      n = n + 1;
      $display("n=%0d", n);
    end
  endtask
  initial count();
endmodule
