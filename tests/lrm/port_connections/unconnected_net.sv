// 23.3.3.3: an unconnected input or inout wire carries z. An input with a data
// type but no kind is a wire too (23.2.2.3).
module child(input [3:0] a, inout [1:0] b, input logic c);
endmodule

module top;
  child i(.a(), .b(), .c());

  initial begin
    #1 $display("input %b", i.a);
    $display("inout %b", i.b);
    $display("input logic %b", i.c);
  end
endmodule
