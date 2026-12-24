// 11.4.12: a select of a concatenation is not a target, even when it selects
// every bit.
module src(output logic [3:0] o);
  assign o = 4'b1001;
endmodule

module t;
  logic [1:0] a, b;
  wire  [1:0] p, q;
  src u(.o({p, q}));
  initial begin
    {a, b}[3:0] = 4'b0110;
    #1 $display("%b %b %b %b", a, b, p, q);
  end
endmodule
