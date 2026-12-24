// 23.3.2.2, 23.3.3.2: an explicit empty connection leaves an input variable
// unconnected even if the port has a default, so it carries the default initial
// value of its data type.
module child(input en, input var logic [3:0] p = 4'h5);
endmodule

module top;
  child omitted(.en(1'b1));
  child empty(.en(1'b1), .p());

  initial begin
    #1 $display("omitted %b", omitted.p);
    $display("empty %b", empty.p);
  end
endmodule
