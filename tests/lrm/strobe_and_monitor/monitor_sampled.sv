// $sampled(a) changes one step after a does, and that change causes a display of its own.
module top;
  bit a;
  bit tick;

  initial begin
    $monitor("%0d: a=%b sampled=%b", $time, a, $sampled(a));
    #10 a = 1;
    #10 tick = 1;
    #10 tick = 0;
    #10 $finish;
  end
endmodule
