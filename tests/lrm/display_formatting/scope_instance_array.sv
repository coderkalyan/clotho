// %m in an element of an instance array includes the index of the element.
module leaf (input logic go);
  always @(posedge go) $display("%m");
endmodule

module top;
  logic [1:0] go = 2'b00;
  leaf u [1:0] (.go(go));
  initial begin
    #1 go = 2'b01;
    #1 go = 2'b11;
  end
endmodule
