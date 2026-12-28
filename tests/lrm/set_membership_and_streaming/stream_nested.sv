// 11.4.14, 11.4.14.1: a stream as an operand of another is re-ordered on its own first.
module top;
  logic [3:0] a = 4'b1x0z;
  logic [7:0] b = 8'h1x;
  logic [7:0] c = 8'hz4;
  logic [3:0] r;
  logic [15:0] s;
  byte bq [$] = '{8'h12, 8'h34};
  byte dq [$];
  initial begin
    r = {<<2{ {<<1{a}} }};
    $display("inner and outer << %b", r);
    s = {>>{ {<<4{b}}, c }};
    $display("inner << beside an operand %h", s);
    // The inner stream of a queue is re-ordered before the outer one is.
    dq = {<<8{ {<<4{bq}}, 8'hAB }};
    $write("dynamic inner and outer");
    foreach (dq[i]) $write(" %h", dq[i]);
    $write("\n");
  end
endmodule
