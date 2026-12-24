module top;
  logic p, q;
  logic m [0:1];
  initial begin
    force '{p, q} = m;
  end
endmodule
