// Disabling the block that forms one branch of a fork ends only that branch, and the
// join counts it as ended (9.6.2, example 6).
module top;
  initial begin
    fork : f
      begin : w
        #100 $display("w finished");
      end
      begin
        #5 disable w;
        #10 $display("other branch at %0d", $time);
      end
    join
    $display("joined at %0d", $time);
  end
endmodule
