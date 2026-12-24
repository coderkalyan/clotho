// Entering or leaving a begin-end block leaves its static variable alone.
module m;
  initial
    repeat (3) begin
      int n;
      n++;
      $display("n=%0d", n);
    end
endmodule
