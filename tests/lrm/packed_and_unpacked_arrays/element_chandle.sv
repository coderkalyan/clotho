module top;
  chandle h [2];
  initial begin
    $display("%b", h[0] == null);
    h[1] = null;
    h[0] = h[1];
    $display("%b", h[0] != null);
  end
endmodule
