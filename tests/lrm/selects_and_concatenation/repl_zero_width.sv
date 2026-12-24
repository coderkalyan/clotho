// 11.4.12.1: a replication with a multiplier of zero has size zero and is
// ignored, so the same padding expression works for every P.
module pad #(parameter P = 8) (input logic [7:0] a, output wire [7:0] b);
  assign b[7:0] = { {8-P{1'b1}}, a[P-1:0] };
endmodule

module t;
  logic [7:0] a = 8'h12;
  wire  [7:0] full, part;
  pad #(.P(8)) u8(.a(a), .b(full));
  pad #(.P(5)) u5(.a(a), .b(part));
  initial begin
    #1 $display("P=8 %h", full);
    $display("P=5 %h", part);
  end
endmodule
