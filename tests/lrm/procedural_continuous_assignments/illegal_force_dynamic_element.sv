module top;
  int d[];
  initial begin
    d = new[2];
    force d[0] = 1;
  end
endmodule
