module top;
  chandle h [2];
  int i;
  initial begin
    i = 2;
    $display("%b", h[i] == null);
  end
endmodule
