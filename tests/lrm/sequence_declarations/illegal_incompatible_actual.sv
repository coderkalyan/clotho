// 16.8.1: the type of an actual shall be cast compatible with the type of its formal.
module top;
  class C;
    int x;
  endclass

  bit clk;
  C h;

  sequence s(bit x);
    x;
  endsequence

  cover property (@(posedge clk) s(h));
endmodule
