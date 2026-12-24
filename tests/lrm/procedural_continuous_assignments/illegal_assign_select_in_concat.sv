module top;
  logic a;
  logic [3:0] v;
  initial begin
    assign {a, v[0]} = 2'b11;
  end
endmodule
