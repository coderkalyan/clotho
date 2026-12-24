// Every delay counts from entry to the fork; join waits for the last in time.
module m;
  initial begin
    #10;
    fork
      #20 $display("%0d: d", $time);
      #15 $display("%0d: c", $time);
      #10 $display("%0d: b", $time);
      #5 $display("%0d: a", $time);
    join
    $display("%0d: after", $time);
  end
endmodule
