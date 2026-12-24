module top;
  logic p, q;
  logic m [0:1];
  initial begin
    assign '{p, q} = m;
  end
endmodule
