// 10.6: a force is an assignment, so x and z become 0 in a 2-state variable.
module top;
  logic [3:0] a = 4'b1x0z;
  bit [3:0] v = 4'b1111;

  initial begin
    force v = a;
    #1 $display("forced: %b", v);
    release v;
    #1 $display("released: %b", v);
  end
endmodule
