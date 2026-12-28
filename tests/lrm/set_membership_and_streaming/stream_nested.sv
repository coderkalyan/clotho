// 11.4.14, 11.4.14.1: a stream as an operand of another is re-ordered on its own first.
module top;
  logic [3:0] a = 4'b1x0z;
  logic [7:0] b = 8'h1x;
  logic [7:0] c = 8'hz4;
  logic [3:0] r;
  logic [15:0] s;
  initial begin
    r = {<<2{ {<<1{a}} }};
    $display("inner and outer << %b", r);
    s = {>>{ {<<4{b}}, c }};
    $display("inner << beside an operand %h", s);
  end
endmodule
