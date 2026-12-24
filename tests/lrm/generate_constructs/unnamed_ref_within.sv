// 27.5, 23.6: what an unnamed block holds can be named from the block and from instances in it.
module child;
  initial #2 $display("child %0d", s.v);
endmodule

module top;
  if (1) begin
    if (1) begin : s
      int v = 8;
    end
    child u();
    initial #1 $display("block %0d", s.v);
  end
endmodule
