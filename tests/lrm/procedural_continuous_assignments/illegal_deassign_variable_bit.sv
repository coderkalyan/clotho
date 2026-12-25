// 10.6.1 (ruling): part of a variable cannot be deassigned.
module top;
  logic [1:0] v;
  initial begin
    assign v = 2'b11;
    deassign v[0];
  end
endmodule
