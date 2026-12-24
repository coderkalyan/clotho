// 23.3.3.8, 10.7: the port's width is the context of the connected expression.
module child(input var logic [7:0] p);
endmodule

module top;
  logic [3:0] a = 4'hF, b = 4'h1;
  child sum(a + b);
  child fill('1);

  initial begin
    #1 $display("sum %h", sum.p);
    $display("fill %h", fill.p);
  end
endmodule
