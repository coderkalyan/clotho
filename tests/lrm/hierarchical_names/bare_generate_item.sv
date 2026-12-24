// 27.5: a generate block without begin and end is still an unnamed block, which hides u.
module leaf;
  int v = 1;
endmodule

module top;
  if (1) leaf u();

  initial begin
    #1;
    $display("%0d", u.v);
  end
endmodule
