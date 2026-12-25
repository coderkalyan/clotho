module top;
  logic a, b, v;
  initial begin
    force v = (a = b);
  end
endmodule
