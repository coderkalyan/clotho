// 9.2: an always procedure starts at the beginning of simulation and repeats.
module top;
  always begin
    $display("start at %0d", $time);
    #3 $display("middle at %0d", $time);
    #2;
  end

  initial #12 $finish;
endmodule
