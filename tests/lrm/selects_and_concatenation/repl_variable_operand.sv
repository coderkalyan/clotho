// 11.4.12.1: a replication of a variable joins as many copies as one of a
// literal does, past a machine word, for an operand of one bit, of a byte with x
// and z, of a 2-state byte and of more than a word.
module t;
  logic        one     = 1'b1;
  logic        unknown = 1'bx;
  logic [7:0]  a       = 8'b1x0z1010;
  bit   [7:0]  b       = 8'hA5;
  logic [65:0] w       = 66'h2_dead_beef_cafe_f00d;
  initial begin
    $display("one bit %h", {72{one}});
    $display("unknown bit %h", {72{unknown}});
    $display("byte with x and z %b", {9{a}});
    $display("2-state byte %h", {25{b}});
    $display("wide %h", {3{w}});
  end
endmodule
