// Ruling on 10.6.1: a procedural assign can have a stream of whole variables as its target, and so can a deassign.
module top;
  logic [7:0] a, b;
  logic [15:0] c = 16'h0102;
  initial begin
    assign {<<8{a, b}} = c;
    #1 c = 16'h0304;
    a = 8'hFF;
    #1 $display("assigned %h %h", a, b);
    deassign {<<8{a, b}};
    a = 8'hFF;
    $display("deassigned %h %h", a, b);
  end
endmodule
