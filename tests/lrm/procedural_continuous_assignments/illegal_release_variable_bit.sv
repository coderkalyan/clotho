// 10.6.2 (ruling): part of a variable cannot be released.
module top;
  logic [1:0] v;
  initial begin
    force v = 2'b11;
    release v[0];
  end
endmodule
