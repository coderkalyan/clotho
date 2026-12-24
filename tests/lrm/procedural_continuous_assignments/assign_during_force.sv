// 10.6.2: an assign executed while the variable is forced has no visible effect
// until the release, which finds it active.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] v = 4'd1;

  initial begin
    force v = 4'd9;
    #1 assign v = a;
    #1 $display("assigned while forced: %0d", v);
    release v;
    #1 $display("released: %0d", v);
  end
endmodule
