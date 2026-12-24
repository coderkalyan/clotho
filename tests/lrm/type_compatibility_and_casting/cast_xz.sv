// x and z become 0 in a cast to a 2-state type and survive every other cast.
module top;
  logic [3:0] v = 4'b1x0z;
  integer g;
  initial begin
    $display("int %0d", int'(v));
    g = integer'(v);
    $display("integer %b", g[3:0]);
    $display("size %b", 3'(v));
    $display("sign %b", signed'(v));
  end
endmodule
