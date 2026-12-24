// 23.3.2, 23.6, 26.2: a downward name in a module reaches the child of the same instance,
// to read and to write, and the child's own logic follows. A package variable is one
// variable for all instances. They add to it at times 4 and 5.
package p;
  int total = 0;
endpackage

module leaf;
  logic [7:0] v = 8'd0;
  wire [7:0] dbl = v * 8'd2;
endmodule

module holder(input logic [7:0] step, input logic [7:0] slot);
  leaf l();
  initial begin
    #1 l.v = step;
    #2 l.v = l.v + step;
    #(slot) p::total = p::total + l.dbl;
  end
endmodule

module top;
  holder h0(.step(8'd1), .slot(8'd1));
  holder h1(.step(8'd10), .slot(8'd2));
  initial begin
    #2 $display("after one write: %0d %0d", h0.l.dbl, h1.l.dbl);
    #4 $display("after two writes: %0d %0d", h0.l.dbl, h1.l.dbl);
    $display("package total: %0d", p::total);
  end
endmodule
