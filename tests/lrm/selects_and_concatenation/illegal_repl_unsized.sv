// 11.4.12, 11.4.12.1: the inner braces of a replication are a concatenation,
// so an unsized constant is not allowed there; only the multiplier may be one.
module t;
  logic [3:0] a = 4'h3;
  logic [7:0] r;
  initial begin
    r = {4'd5, a};
    $display("%h", r);
    r = {2{5}};
    $display("%h", r);
  end
endmodule
