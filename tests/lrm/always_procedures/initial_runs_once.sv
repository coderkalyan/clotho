// 9.2.1: an initial procedure executes once; 9.2: each one is its own process.
module top;
  initial begin
    $display("first: start");
    #4 $display("first: end at %0d", $time);
  end

  initial #2 $display("second: at %0d", $time);

  initial #20 $finish;
endmodule
