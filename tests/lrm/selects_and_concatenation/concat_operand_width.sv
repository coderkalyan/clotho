// 11.6.1, Table 11-21: an operand of a concatenation or a replication is
// self-determined, so a 4-bit sum loses its carry whatever the target.
module t;
  logic [3:0]  a = 4'hF;
  logic [3:0]  b = 4'h2;
  logic [11:0] r;
  initial begin
    r = {a + b};
    $display("alone %h", r);
    r = {1'b1, a + b};
    $display("second %h", r);
    r = {2{a + b}};
    $display("replicated %h", r);
  end
endmodule
