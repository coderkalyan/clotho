// An always procedure whose outermost block is disabled starts over, with a new
// delay (9.6.2, example 7). The second trigger comes before the first pulse ends.
module top;
  logic q;
  event retrig;

  always begin : monostable
    #250 q = 0;
  end

  always @retrig begin
    disable monostable;
    q = 1;
  end

  always @(q)
    $display("q=%b at %0d", q, $time);

  initial begin
    #100 ->retrig;
    #200 ->retrig;
    #300 $finish;
  end
endmodule
