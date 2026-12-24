// 10.4.2: an automatic variable is no more legal as one item of a concatenation.
module top;
  logic [3:0] s;

  initial begin
    automatic logic [3:0] a;
    {s, a} <= 8'h12;
  end
endmodule
