// A delayed assignment unpacks into a reordering streaming concatenation: p
// takes the low four bits and q the high four. Only p is forced.
module top;
  logic [7:0] a;
  logic [3:0] p, q;
  assign #5 {<<4{p, q}} = a;
  initial begin
    a = 8'ha5;
    #10 $display("initial p=%h q=%h", p, q);
    force p = 4'hf;
    #10 a = 8'h3c;
    #10 $display("forced p=%h q=%h", p, q);
    release p;
    #10 $display("released p=%h q=%h", p, q);
    $finish;
  end
endmodule
