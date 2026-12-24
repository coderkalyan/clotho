// 10.2 (Table 10-1), A.8.5: every operand of a concatenation target must
// itself be a legal target; a constant is not.
module src(output logic [3:0] o);
  assign o = 4'b1001;
endmodule

module t;
  logic [1:0] a, b;
  wire  [1:0] p, q;
  src u(.o({p, q}));
  initial begin
    {a, 2'b00} = 4'b0110;
    #1 $display("%b %b %b %b", a, b, p, q);
  end
endmodule
